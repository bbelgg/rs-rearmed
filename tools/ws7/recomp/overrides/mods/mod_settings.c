// The mods' settings page (runtime/rc_settings.h). One source for both editions, built as a mod is. It is drawn over the
// game with the overlay API and is no menu of the game's: a mod's settings are known only as it loads, after the game's
// menus are made (tools/play-native/cache_overlay.py), and this way it is the same page in either game, in a song too.
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mod_settings.h"
#include "rc_hook.h"
#include "rc_settings.h"
#include "rc_who.h"
#include "rs_mod_time.h"
#include "rs_overlay.h"

#define MAX_SETTINGS 256
#define MAX_CHOICES 16
#define ROWS 12  // shown at a time

typedef struct {
  char *page, *id, *label, *help, *choice[MAX_CHOICES], *file;
  int n, value;
  void (*changed)(int, void *);
  void *user;
} setting;
static setting g_s[MAX_SETTINGS];
static int g_n, g_open, g_at, g_top;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;  // the page is drawn on the render thread

int rs_settings_count(void) { return g_n; }
int rs_settings_is_open(void) { return __atomic_load_n(&g_open, __ATOMIC_ACQUIRE); }

// --- what is kept ------------------------------------------------------------------------------------------------
// "id = CHOICE" as the line has it: the id's place and the text's, both ended; 0 for another line
static int parse(char *line, char **id, char **text) {
  char *eq = strchr(line, '=');
  if (!eq || line[0] == '#') return 0;
  char *e = eq;
  while (e > line && strchr(" \t", e[-1])) e--;
  *e = 0;
  *id = line + strspn(line, " \t");
  *text = eq + 1 + strspn(eq + 1, " \t");
  (*text)[strcspn(*text, "\r\n")] = 0;
  return **id != 0;
}

static void load(setting *s) {
  FILE *f = s->file ? fopen(s->file, "r") : NULL;
  char line[512], *id, *text;
  while (f && fgets(line, sizeof line, f))
    if (parse(line, &id, &text) && !strcmp(id, s->id))
      for (int k = 0; k < s->n; k++) if (!strcasecmp(text, s->choice[k])) s->value = k;
  if (f) fclose(f);
}

// The mod's file again: its settings that aren't there now (an older or a newer version's) stay as they are
static int save(const setting *s) {
  if (!s->file) return -1;
  char part[1100], line[512];
  snprintf(part, sizeof part, "%s.part", s->file);
  FILE *in = fopen(s->file, "r"), *out = fopen(part, "w");
  int ended = 1;  // the last line kept has its end (a file edited by hand may lack it)
  while (out && in && fgets(line, sizeof line, in)) {
    char copy[sizeof line], *id, *text;
    memcpy(copy, line, sizeof line);
    int known = 0;
    if (parse(copy, &id, &text))
      for (int k = 0; k < g_n; k++) known |= g_s[k].file && !strcmp(g_s[k].file, s->file) && !strcmp(g_s[k].id, id);
    if (!known) fputs(line, out), ended = strchr(line, '\n') != NULL;
  }
  if (in) fclose(in);
  if (!out) return -1;
  if (!ended) fputc('\n', out);
  for (int k = 0; k < g_n; k++)
    if (g_s[k].file && !strcmp(g_s[k].file, s->file)) fprintf(out, "%s = %s\n", g_s[k].id, g_s[k].choice[g_s[k].value]);
  int bad = ferror(out);
  if (fclose(out) || bad || rename(part, s->file)) {
    unlink(part);
    fprintf(stderr, "[rc] settings: %s is not written\n", s->file);
    return -1;
  }
  return 0;
}

// --- the page ----------------------------------------------------------------------------------------------------
static struct {
  int (*fill)(rs_overlay_frame *, float, float, float, float, uint32_t);
  int (*text)(rs_overlay_frame *, const char *, float, float, float, int, uint32_t);
  int (*size)(rs_overlay_frame *, const char *, float, float *, float *);
} ov;
static int g_page;  // 0 not looked at, 1 the page can be shown, -1 it can't

static void no_page(void) {
  __atomic_store_n(&g_page, -1, __ATOMIC_RELEASE);
  fprintf(stderr, "[rc] settings: no page here (nothing to draw it with): settings.txt has them\n");
}

static void draw(rs_overlay_frame *f, void *user) {
  (void)user;
  if (!rs_settings_is_open()) return;
  static int texts;  // text has been drawn. Whether it can be is known only here: on Linux without FreeType it can't
  if (!texts && ov.size(f, "MOD SETTINGS", 30, NULL, NULL)) {
    __atomic_store_n(&g_open, 0, __ATOMIC_RELEASE);
    no_page();
    return;
  }
  texts = 1;
  pthread_mutex_lock(&g_lock);
  // in units of a 720th of the height, on a panel in the middle
  float u = (float)f->height / 720, w = 760 * u, h = 600 * u;
  if (w > (float)f->width * 0.96f) w = (float)f->width * 0.96f;
  float x = ((float)f->width - w) / 2, y = 60 * u, in = 28 * u, at = y + 80 * u;
  ov.fill(f, 0, 0, (float)f->width, (float)f->height, 0x00000080);
  ov.fill(f, x, y, w, h, 0x101418f0);
  ov.fill(f, x, y, w, 4 * u, 0xe8a020ff);
  ov.text(f, "MOD SETTINGS", x + in, y + 22 * u, 30 * u, RS_OVERLAY_LEFT, 0xffffffff);
  for (int k = g_top; k < g_n && k < g_top + ROWS; k++) {
    const setting *s = &g_s[k];
    float top = at + (float)(k - g_top) * 36 * u;
    if (k == g_at) ov.fill(f, x + in / 2, top - 4 * u, w - in, 32 * u, 0xe8a02060);
    char label[300];
    int first = k == g_top || strcmp(g_s[k - 1].page, s->page);
    snprintf(label, sizeof label, "%s%s%s", first ? s->page : "", first ? ":  " : "      ", s->label);
    ov.text(f, label, x + in, top, 20 * u, RS_OVERLAY_LEFT, k == g_at ? 0xffffffff : 0xc8ccd0ff);
    ov.text(f, s->choice[s->value], x + w - in, top, 20 * u, RS_OVERLAY_RIGHT, k == g_at ? 0xffd080ff : 0xc8ccd0ff);
  }
  char where[32];
  snprintf(where, sizeof where, "%d / %d", g_at + 1, g_n);
  ov.text(f, where, x + w - in, y + 28 * u, 18 * u, RS_OVERLAY_RIGHT, 0x90969cff);
  if (g_s[g_at].help) ov.text(f, g_s[g_at].help, x + in, y + h - 72 * u, 17 * u, RS_OVERLAY_LEFT, 0xe0e4e8ff);
  ov.text(f, "Arrow keys: choose and change     Escape: close", x + in, y + h - 38 * u, 15 * u, RS_OVERLAY_LEFT, 0x90969cff);
  pthread_mutex_unlock(&g_lock);
}

// 1 when the page can be shown: the overlay API is there, with its text
static int page_ready(void) {
  int state = __atomic_load_n(&g_page, __ATOMIC_ACQUIRE);
  if (state) return state > 0;
  int (*version)(void) = (int (*)(void))dlsym(RTLD_DEFAULT, "rs_overlay_api_version");
  int (*reg)(rs_overlay_fn, void *) = (int (*)(rs_overlay_fn, void *))dlsym(RTLD_DEFAULT, "rs_overlay_register");
  *(void **)&ov.fill = dlsym(RTLD_DEFAULT, "rs_overlay_fill_rect");
  *(void **)&ov.text = dlsym(RTLD_DEFAULT, "rs_overlay_draw_text");
  *(void **)&ov.size = dlsym(RTLD_DEFAULT, "rs_overlay_text_size");
  if (!version || version() < 2 || !reg || !ov.fill || !ov.text || !ov.size || reg(draw, NULL)) return no_page(), 0;
  __atomic_store_n(&g_page, 1, __ATOMIC_RELEASE);
  return 1;
}

int rc_settings_open(void) {
  if (!g_n) return -1;
  if (!rs_keys_ready()) {
    static int said;
    if (!said++) fprintf(stderr, "[rc] settings: no page here (no keys to change it with): settings.txt has them\n");
    return -1;
  }
  if (!page_ready()) return -1;
  __atomic_store_n(&g_open, 1, __ATOMIC_RELEASE);
  return 0;
}

static int on_open_key(const rc_key_event *e, void *user) {
  (void)user;
  if (e->down) rc_settings_open();
  return 1;
}

void rs_settings_key(const rc_key_event *e) {
  if (!e->down || !g_n) return;
  setting *s = &g_s[g_at];
  int by = 0;
  pthread_mutex_lock(&g_lock);
  switch (e->code) {
  case 0x35: __atomic_store_n(&g_open, 0, __ATOMIC_RELEASE); break;  // Escape
  case 0x1f: if (e->mods & RC_KEY_CTRL) __atomic_store_n(&g_open, 0, __ATOMIC_RELEASE); break;  // Control+O
  case 0x7e: g_at = (g_at + g_n - 1) % g_n; break;  // Up
  case 0x7d: g_at = (g_at + 1) % g_n; break;        // Down
  case 0x7b: by = -1; break;                        // Left
  case 0x7c: case 0x24: case 0x31: by = 1; break;   // Right, Return, Space
  }
  if (g_at < g_top) g_top = g_at;
  if (g_at >= g_top + ROWS) g_top = g_at - ROWS + 1;
  if (by) {
    s->value = (s->value + by + s->n) % s->n;
    save(s);
  }
  pthread_mutex_unlock(&g_lock);
  if (by && s->changed) RS_MOD_CALL(s->changed, s->changed(s->value, s->user));
}

// --- the calls ---------------------------------------------------------------------------------------------------
static int id_ok(const char *id) {
  for (const char *p = id; *p; p++)
    if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.", *p)) return 0;
  return *id && strlen(id) < 64;
}

// The mod a setting is of, by an address in it: what it gave is its own. The return address is the last to ask, as a
// call that ends a function is made as a jump, and returns to that function's caller (the loader, from a constructor).
static const void *mod_of(const rc_setting *a, const void *caller) {
  const void *own[] = {(const void *)a->changed, a, a->id, a->page, a->label};
  Dl_info d;
  for (size_t k = 0; k < sizeof own / sizeof *own; k++) if (own[k] && dladdr(own[k], &d) && d.dli_fbase) return own[k];
  return caller;
}

int rc_setting_add(const rc_setting *a) {
  static const char *const off_on[] = {"OFF", "ON", NULL};
  const void *caller = __builtin_return_address(0);
  if (a && a->size >= sizeof *a) caller = mod_of(a, caller);
  const char *who = rc_who(caller);
  if (!a || a->size < sizeof *a || !a->page || !a->id || !id_ok(a->id) || !a->label) {
    fprintf(stderr, "[rc] settings: one %s asked for has no page, id or label\n", who);
    return -1;
  }
  const char *const *choices = a->choices ? a->choices : off_on;
  int n = 0;
  while (choices[n]) n++;
  char dir[1024], file[1100] = "";
  if (!rc_mod_dir_for(caller, dir, sizeof dir)) snprintf(file, sizeof file, "%s/settings.txt", dir);
  pthread_mutex_lock(&g_lock);
  int twice = 0;
  for (int k = 0; k < g_n; k++) twice |= *file && g_s[k].file && !strcmp(g_s[k].file, file) && !strcmp(g_s[k].id, a->id);
  if (twice) {  // (the two would be one line of the file)
    pthread_mutex_unlock(&g_lock);
    fprintf(stderr, "[rc] settings: %s's %s isn't added: it has one of that id already\n", who, a->id);
    return -1;
  }
  int at = n < 2 || n > MAX_CHOICES || g_n == MAX_SETTINGS ? -1 : g_n;
  if (at < 0) {
    pthread_mutex_unlock(&g_lock);
    fprintf(stderr, "[rc] settings: %s's %s isn't added: 2 to %d choices, %d settings at most\n", who, a->id, MAX_CHOICES,
            MAX_SETTINGS);
    return -1;
  }
  setting *s = &g_s[at];
  *s = (setting){strdup(a->page), strdup(a->id), strdup(a->label), a->help ? strdup(a->help) : NULL, {0},
                 *file ? strdup(file) : NULL, n, a->value >= 0 && a->value < n ? a->value : 0, a->changed, a->user};
  for (int k = 0; k < n; k++) s->choice[k] = strdup(choices[k]);
  load(s);
  g_n++;
  pthread_mutex_unlock(&g_lock);
  if (!at) rc_key_on("ctrl+O", on_open_key, NULL);
  return at;
}

int rc_setting_get(int h) { return h >= 0 && h < g_n ? g_s[h].value : -1; }

int rc_setting_set(int h, int value) {
  if (h < 0 || h >= g_n || value < 0 || value >= g_s[h].n) return -1;
  pthread_mutex_lock(&g_lock);
  g_s[h].value = value;
  int r = save(&g_s[h]);
  pthread_mutex_unlock(&g_lock);
  return r;
}
