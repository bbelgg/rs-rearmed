// Adv Display Settings' own options, the part that is one source for both editions (menu_options.h): the options,
// their values, where a change is written and why one can't be changed now. Nothing here touches the game.
//
// An option is an RS Re-ARMed switch (the renderer: its file). Its value is the one this run started with (the
// launcher passes options.env), and a change is written to options.env, the file the installer's Settings and
// switches... writes, so the two never differ; the default takes its line out. It takes effect when the game next
// starts. A switch set for the session (launchctl setenv; for the renderer RS_GL_BACKEND) wins over the file at
// every start, as it does over the installer's page, so its row shows the session's value, locked ("SET FOR THIS
// SESSION": session_set). Learn & Play has Metal only: its list leaves out the renderer and the OpenGL engine. On
// Linux each game's list is that system's (LINUX_LIST).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "menu_options.h"
#include "mod_settings.h"
#include "mods_shared.h"
#include "rsp_scale.h"

#define OFF_ON {"0", "1"}, {"$[31679]", "$[31678]"}  // the game's own Off and On
enum { METAL = RS_MENU_METAL, OPENGL = RS_MENU_OPENGL };
rs_menu_option rs_menu_opts[] = {
    {"rsFrameRate", "RS_FPS", 1, 0, 4, 0, {"", "30", "60", "120"}, {"DISPLAY", "30", "60", "120"}, 0},
    {"rsAnyWindowShape", "RS_WINDOW_ANY_SHAPE", 0, 0, 2, 1, OFF_ON, 0},
    {"rsRenderer", NULL, 1, 0, 2, 0, {"metal", "opengl"}, {"METAL", "OPENGL"}, 1},
    {"rsMultithreadedGL", "RS_GL_MTENGINE", 0, OPENGL, 2, 0, OFF_ON, 1},
    {"rsLowLatency", "RS_METAL_DRAWABLES", 0, METAL, 2, 0, {"", "2"}, {"$[31679]", "$[31678]"}, 0},
    {"rsMetalFXUpscaling", "RS_METAL_UPSCALE", 0, METAL, 2, 1, OFF_ON, 0},
    {"rsFullRetina", "RS_METAL_RETINA", 0, METAL, 2, 0, OFF_ON, 0},
    {"rsRenderScale", "RS_METAL_SCALE", 1, METAL, 6, 3, {"50", "75", "90", "", "150", "200"},
     {"50%", "75%", "90%", "100%", "150%", "200%"}, 0},
    {"rsSharpening", "RS_METAL_SHARPEN", 1, METAL, 4, 0, {"", "30", "60", "100"}, {"OFF", "LOW", "MEDIUM", "HIGH"}, 0},
    {"rsAntiAliasing", "RS_METAL_MSAA", 1, METAL, 4, 2, {"1", "2", "4", "8"}, {"OFF", "2X", "4X", "8X"}, 0},
    {"rsTextureFiltering", "RS_METAL_ANISO", 1, METAL, 5, 4, {"1", "2", "4", "8", "16"},
     {"1X", "2X", "4X", "8X", "16X"}, 0},
    {"rsColor", "RS_METAL_COLORS", 1, METAL, 2, 0, {"", "vivid"}, {"SRGB", "VIVID"}, 0},
#ifdef __linux__  // in COLOR's place, whose Vivid is one of its levels (linux/src/hdr.h; cache_overlay.py LINUX_HDR)
    {"rsHdr", "RS_HDR", 1, 0, 4, 0, {"", "vivid", "auto", "glow"}, {"OFF", "VIVID COLORS", "AUTO HDR", "REAL GLOW"}, 0},
#endif
    {"rsPerformanceOverlay", "RS_METAL_HUD", 0, METAL, 2, 0, OFF_ON, 0},
    {"rsModSettings", "", 0, 0, 1, 0, {""}, {"OPEN"}, 0, .page = 1},
};
const size_t rs_menu_nopts = sizeof rs_menu_opts / sizeof *rs_menu_opts;
#define NOPTS rs_menu_nopts
typedef rs_menu_option option;

static int g_lp;  // Learn & Play's list

// On Linux the renderer is the installer's to choose (linux/src/renderer.c): the renderer's choice and Metal's options
// are not in its list (cache_overlay.py, LINUX_MENU_OPTIONS), and the OpenGL engine's row, Mesa's there, is open unless
// Vulkan draws.
#ifdef __linux__
enum { LINUX_LIST = 1 };
#else
enum { LINUX_LIST = 0 };
#endif

// The Metal renderer's switches the Linux build has on OpenGL (linux/src/upscale.c, linux/gl/picture_gl.c, the
// launcher's MangoHud): in its list, and open there (cache_overlay.py LINUX_PICTURE, in the same order)
static int linux_has(const option *o) {
  static const char *const ids[] = {"rsLowLatency", "rsMetalFXUpscaling", "rsFullRetina", "rsRenderScale",
                                    "rsSharpening", "rsAntiAliasing", "rsTextureFiltering", "rsPerformanceOverlay"};
  for (size_t i = 0; i < sizeof ids / sizeof *ids; i++)
    if (!strcmp(o->id, ids[i])) return 1;
  return 0;
}

// Learn & Play on Linux has the same list, Mesa's OpenGL engine included (cache_overlay.py LP_LINUX_MENU_OPTIONS)
int rs_menu_opt_here(const option *o) {
  if (LINUX_LIST && ((o->only == METAL && !linux_has(o)) || !o->env)) return 0;
  if (LINUX_LIST) return 1;
  return !(g_lp && o->mac_only);
}

// The game's own compare is in any case (it has "buttons.<id>.states"; a press gives "Buttons.<id>.States").
option *rs_menu_opt_of_path(const char *path) {
  for (size_t i = 0; i < NOPTS; i++)
    if (path && rs_menu_opts[i].path && rs_menu_opt_here(&rs_menu_opts[i]) && !strcasecmp(path, rs_menu_opts[i].path))
      return &rs_menu_opts[i];
  return NULL;
}
option *rs_menu_opt_of_id(const char *id) {
  for (size_t i = 0; i < NOPTS; i++)
    if (rs_menu_opt_here(&rs_menu_opts[i]) && !strcmp(rs_menu_opts[i].id, id)) return &rs_menu_opts[i];
  return NULL;
}
option *rs_menu_opt_named(const char *cur) {
  for (size_t i = 0; cur && i < NOPTS; i++)
    if (rs_menu_opt_here(&rs_menu_opts[i]) && (cur == rs_menu_opts[i].name || !strcmp(cur, rs_menu_opts[i].id)))
      return &rs_menu_opts[i];
  return NULL;
}

// Where options.env is: the Mac launcher's RS_NATIVE_HOME, Learn & Play's LP_HOME (win-x86/app/lp_main.c; a build
// started without the app has none, and a change is then not written).
static const char *home(void) {
  const char *h = getenv(g_lp ? "LP_HOME" : "RS_NATIVE_HOME");
  return h && *h ? h : NULL;
}

// A checkbox whose switch is 0 or 1, a toggle as the launchers read it (not Low Latency's none or 2).
static int is_toggle(const option *o) { return !o->slider && !strcmp(o->value[1], "1"); }

// The Mac's RS_METAL_COLORS=vivid, which counts for HDR's Vivid colours where RS_HDR isn't set (rsl_hdr_asked)
static int is_hdr(const option *o) { return !strcmp(o->id, "rsHdr"); }
static int colours_vivid(void) {
  const char *v = getenv("RS_METAL_COLORS");
  return v && !strcmp(v, "vivid");
}

// The choice a value of the option's switch is: a toggle's off when it starts with 0, n, N, f or F (as the launchers
// read toggles), another checkbox's (Low Latency's) and a slider's by its value in any case; the default without one,
// -1 for another value.
static int choice_of(const option *o, const char *v) {
  if (!v || !*v) return is_hdr(o) && colours_vivid() ? 1 : o->dflt;
#ifdef __ANDROID__
  if (o->env && !strcmp(o->env, "RS_HUD")) return strcmp(v, "0") != 0;  // (1, the frame rate alone, is on too)
  if (!strcmp(o->id, "rsFrameRate") && !strcmp(v, "60")) return o->dflt;
#endif
  if (is_hdr(o) && (!strcmp(v, "off") || !strcmp(v, "0"))) return o->dflt;
  if (is_toggle(o)) return !strchr("0nNfF", v[0]);
  for (int i = 0; i < o->n; i++)
    if (!strcasecmp(v, o->value[i])) return i;
  return -1;
}
// A renderer's name as the shell reads it (rsp_renderer_parse: any case, white space around it): METAL - 1 or
// OPENGL - 1, -1 for anything else.
static int renderer_named(const char *s) {
  char v[8], more[2];
  if (!s || sscanf(s, " %7s %1s", v, more) != 1) return -1;
  if (!strcasecmp(v, "metal")) return METAL - 1;
  return !strcasecmp(v, "gl") || !strcasecmp(v, "opengl") ? OPENGL - 1 : -1;
}
static int renderer_file(const option *o) {  // the renderer's choice in its file
  char path[1024], v[32] = "";
  if (!home()) return o->dflt;
  snprintf(path, sizeof path, "%s/renderer", home());  // the renderer's file (docs/mac/details/INSTALL.md, Renderer)
  FILE *f = fopen(path, "r");
  if (f) {
    if (fscanf(f, "%31s", v) != 1) v[0] = 0;
    fclose(f);
  }
  if (!strcasecmp(v, "gl")) return OPENGL - 1;  // as the launcher and the game read the file: gl is OpenGL too
  return choice_of(o, v);
}
static int choice_now(const option *o) {
  if (o->env) return choice_of(o, getenv(o->env));
  return o->session ? renderer_named(getenv("RS_GL_BACKEND")) : renderer_file(o);
}
const char *rs_menu_choice_text(const option *o, int c) {
  if (c >= 0 && c < o->n) return o->text[c];
  const char *v = o->env ? getenv(o->env) : NULL;
  return v && *v ? v : o->text[o->dflt];
}

// options.env with KEY's line set to KEY=VALUE, or taken out (VALUE NULL): the other lines kept as they are.
static int save_switch(const char *key, const char *value) {
  if (!home()) return -1;
  char path[1024], part[1100];
  snprintf(path, sizeof path, "%s/options.env", home());
  snprintf(part, sizeof part, "%s.part", path);
  FILE *in = fopen(path, "r"), *out = fopen(part, "w");
  if (!out) {
    if (in) fclose(in);
    return -1;
  }
  size_t klen = strlen(key);
  int done = 0;
  char line[4096];
  while (in && fgets(line, sizeof line, in)) {
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (!strncmp(p, key, klen) && (p[klen] == '=' || p[klen] == ' ' || p[klen] == '\t')) {
      if (!done && value) fprintf(out, "%s=%s\n", key, value);
      done = 1;
      continue;
    }
    fputs(line, out);
  }
  if (!done && value) fprintf(out, "%s=%s\n", key, value);
  if (in) fclose(in);
  int ok = !ferror(out);
  if (fclose(out) || !ok || rename(part, path)) {
    unlink(part);
    return -1;
  }
  return 0;
}
static int save_renderer(const char *value) {
  if (!home()) return -1;
  char path[1024], part[1100];
  snprintf(path, sizeof path, "%s/renderer", home());
  snprintf(part, sizeof part, "%s.part", path);
  FILE *f = fopen(part, "w");
  if (!f) return -1;
  int ok = fprintf(f, "%s\n", value) > 0;
  if (fclose(f) || !ok || rename(part, path)) {
    unlink(part);
    return -1;
  }
  return 0;
}

// --- the session's switches ------------------------------------------------------------------------------------
// The launcher passes options.env's lines as the game's environment, but a switch set for the session (launchctl
// setenv) wins over the file's line (launch.sh, options_env), and the game also has the session's variables the file
// doesn't name. So the session sets a switch when the environment has it with a value options.env's line doesn't
// have, or the file has no line for it. Each run asks once, at its start (a change made in the menu is in the file
// only). For the renderer: an RS_GL_BACKEND from outside the game (rsp_renderer_env_given: not the shell's own
// restart), except the gl the launcher passes for a renderer file of OpenGL. One the file has the same can't be told
// apart.

// options.env's value for KEY as the launcher reads it: the first line KEY=VALUE with a value (for a toggle, 0 or 1),
// the ends' white space taken off both; "" without one.
static void file_value(const char *key, int toggle, char *out, size_t n) {
  char path[1024], line[4096];
  out[0] = 0;
  if (!home()) return;
  snprintf(path, sizeof path, "%s/options.env", home());
  FILE *f = fopen(path, "r");
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    char *k = line, *eq = strchr(line, '='), *v, *e;
    if (!eq) continue;
    *eq = 0;
    v = eq + 1;
    while (*k == ' ' || *k == '\t') k++;
    for (e = eq; e > k && strchr(" \t", e[-1]); e--) e[-1] = 0;
    while (*v == ' ' || *v == '\t') v++;
    for (e = v + strlen(v); e > v && strchr(" \t\r\n\v\f", e[-1]); e--) e[-1] = 0;
    if (strcmp(k, key) || !*v || (toggle && strcmp(v, "0") && strcmp(v, "1"))) continue;
    snprintf(out, n, "%s", v);
    break;
  }
  fclose(f);
}

// The Mac shell's rsp_renderer_env_given (shims/platform/include/rsp_renderer.h), which menu_options.c sets; Learn &
// Play has no renderer choice.
int (*rs_menu_renderer_env_given)(void);

static int session_set(const option *o) {
  if (!o->env) {
    int env = renderer_named(getenv("RS_GL_BACKEND"));
    if (env < 0 || (rs_menu_renderer_env_given && !rs_menu_renderer_env_given())) return 0;
    return !(env == OPENGL - 1 && renderer_file(o) == OPENGL - 1);
  }
  const char *v = getenv(o->env);
  char line[1024];
  if (!v || !*v) return 0;
  file_value(o->env, is_toggle(o), line, sizeof line);
  return strcmp(v, line) != 0;
}

#ifdef __ANDROID__
// The app changed a switch itself (the key bar's MORE): the row says so too
void rs_menu_switched(const char *env, const char *value) {
  for (size_t i = 0; i < NOPTS; i++)
    if (rs_menu_opts[i].env && !strcmp(rs_menu_opts[i].env, env))
      rs_menu_opts[i].now = choice_of(&rs_menu_opts[i], value);
}
#endif

// The Mac's menu_options.c sets it to the shell's rsp_live_switch; Learn & Play has none.
int (*rs_menu_live_switch)(const char *name, const char *value);

// Each edition's glue sets it on Linux, to libRSOpenGL's rs_gfx_switch_default.
int (*rs_menu_switch_default)(const char *name);

// And to whether libRSOpenGL draws with Vulkan. What draws now, not the setting: the menu has no renderer's choice
// there, and where Vulkan was chosen and couldn't start, OpenGL draws, and its engine can be chosen.
int (*rs_menu_vulkan)(void);

void rs_menu_set_choice(option *o, int c) {
  o->now = c;
  const char *v = o->value[c];
  if (is_hdr(o) && !*v && colours_vivid()) v = "off";  // (said, as no line at all would leave that one's Vivid)
  int r = o->env ? save_switch(o->env, !*v || (c == o->dflt && !is_hdr(o)) ? NULL : v) : save_renderer(v);
  int now = o->env && rs_menu_live_switch && rs_menu_live_switch(o->env, v);
  rs_mods_logf("menu options: %s %s%s%s", o->env ? o->env : "renderer", *v ? v : "(default)",
               r ? " (not written)" : "", now ? ", at once" : "");
}

void rs_menu_opts_init(int lp) {
  g_lp = lp;
  for (size_t i = 0; i < NOPTS; i++) {
    option *o = &rs_menu_opts[i];
    char path[96];
    snprintf(path, sizeof path, "buttons.%s.states", o->id);
    o->path = strdup(path);
    // Linux's anti-aliasing is off unless asked for (linux/gl/picture_gl.c): its default is the first choice
    if (LINUX_LIST && !strcmp(o->id, "rsAntiAliasing")) o->dflt = 0;
    // and its texture filtering depends on the graphics: the game's own on a Raspberry Pi's
    int value = LINUX_LIST && o->env && rs_menu_switch_default ? rs_menu_switch_default(o->env) : 0;
    snprintf(path, sizeof path, "%d", value);
    if (value > 0 && choice_of(o, path) >= 0) o->dflt = choice_of(o, path);
#ifdef __ANDROID__  // the app's own stats (android/app/rs_android_hud.c), on for now, at once; 16:9 unless asked for
                    // (rs_android_app.c)
    if (!strcmp(o->id, "rsPerformanceOverlay")) o->env = "RS_HUD", o->value[1] = "", o->dflt = 1;
    if (!strcmp(o->id, "rsAnyWindowShape")) o->dflt = 0;
    // a rate is asked of the phone's screen, and with none asked for it is 60 (android/app/rs_android_pace.c), not the
    // screen's own
    if (!strcmp(o->id, "rsFrameRate")) {
      static const char *const value[] = {"30", "", "90", "120"}, *const text[] = {"30", "60", "90", "120"};
      for (int k = 0; k < 4; k++) o->value[k] = value[k], o->text[k] = text[k];
      o->dflt = 1;
    }
#endif
    o->session = session_set(o);
    o->now = choice_now(o);
    if (o->session && rs_menu_opt_here(o))
      rs_mods_logf("menu options: %s=%s set for this session, its row locked", o->env ? o->env : "RS_GL_BACKEND",
                   getenv(o->env ? o->env : "RS_GL_BACKEND"));
  }
}

int rs_menu_choice(const option *o) { return o->now >= 0 ? o->now : o->dflt; }

// Whether the game starts next at a fixed frame rate: the Frame Rate slider's choice, or for a rate it has no notch for
// (90 or 144, which the installer allows) RS_FPS as the shell reads it (rsp_fps_value: a whole number from 1 to 1000).
static int fixed_rate(const option *fps) {
#ifdef __ANDROID__
  return (void)fps, 0;  // (the frames wait for the phone's screen at any rate it has)
#endif
  if (fps->now >= 0) return fps->now != fps->dflt;
  const char *v = getenv(fps->env);
  if (!v) return 0;
  char *end;
  long n = strtol(v, &end, 10);
  return !*end && n >= 1 && n <= 1000;
}

// Whether the game starts next at a render scale below 100%: its notch's, or a value with no notch (60, hand-set in
// options.env, say) read as the shell reads it, as fixed_rate does the frame rate's.
static int upscaled(const option *scale) {
  if (scale->now >= 0) return scale->now < scale->dflt;
  return rsp_scale_value(getenv(scale->env)) < 1.0;
}

// Why an option can't be changed now, as its row says it (NULL: it can), by the choices the game starts with next:
// an option of one renderer while the other is chosen (Learn & Play: Metal); Low Latency with a fixed frame rate,
// whose presents are not held for the display and have the two drawables already; MetalFX upscaling with nothing
// upscaled (Full Retina at a render scale of 100% or more: the frame has the screen's pixels, or more, scaled down); a
// switch the session sets (session_set).
const char RS_MENU_SESSION[] = "SET FOR THIS SESSION";
const char *rs_menu_locked(const option *o) {
  if (o->page) return rs_settings_count() ? NULL : "NO MOD HAS ANY";
#ifdef __ANDROID__  // (Mesa's and a Wayland desktop's: the list is the PC's, in its copy of the game files)
  if (is_hdr(o) || !strcmp(o->id, "rsMultithreadedGL")) return "NOT ON A PHONE";
#endif
  const option *renderer = rs_menu_opt_of_id("rsRenderer"), *fps = rs_menu_opt_of_id("rsFrameRate");
  const option *retina = rs_menu_opt_of_id("rsFullRetina"), *scale = rs_menu_opt_of_id("rsRenderScale");
  int r = renderer ? rs_menu_choice(renderer) : LINUX_LIST ? OPENGL - 1 : METAL - 1;
  if (LINUX_LIST && rs_menu_vulkan && rs_menu_vulkan()) r = -1;  // (neither of the two)
  if (o->only && o->only - 1 != r && !(LINUX_LIST && linux_has(o))) return o->only == METAL ? "METAL ONLY" : "OPENGL ONLY";
  // (one whose switch has a value it has no choice for, RS_METAL_DRAWABLES=3, stays open: the row is the way to
  // take it out)
  if (!strcmp(o->id, "rsLowLatency") && o->now >= 0 && fixed_rate(fps)) return "DISPLAY RATE ONLY";
  // (on Linux the upscaling is the render scale's alone: a scaled desktop's points are enlarged by the desktop)
  if (!strcmp(o->id, "rsMetalFXUpscaling") && (LINUX_LIST || (retina && rs_menu_choice(retina) == 1)) && !upscaled(scale))
    return "NOT UPSCALING";
  return o->session ? RS_MENU_SESSION : NULL;
}

int rs_menu_bar_row(int n, double y) {
  double thumb = fmax((double)PANEL_H / n, THUMB_LEAST);
  double f = (y - PANEL_Y - thumb / 2) / (PANEL_H - thumb);
  return (int)lround((f < 0 ? 0 : f > 1 ? 1 : f) * (n - 1));
}
int rs_menu_on_bar(double x, double y) {
  int bar = PANEL_X + PANEL_W + BAR_GAP;
  return x >= bar - BAR_REACH / 4 && x < bar + BAR_REACH && y >= PANEL_Y && y < PANEL_Y + PANEL_H;
}
