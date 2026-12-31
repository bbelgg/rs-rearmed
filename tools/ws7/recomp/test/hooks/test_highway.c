// The note highway for the mods (runtime/rc_highway.h, rc_notes.h, rc_play.h, rc_player.h: overrides/mods/highway.c,
// highway_view.c, player_info.c), without a game:
// the object both editions link, over a small stand-in for the runtime and for the song game, which calls the hook
// points in the game's order. That the names are the right functions is the tables' to say, and a game run's to show.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rc.h"
#include "rc_highway.h"
#include "rc_hook.h"
#include "rc_mid.h"
#include "rc_notes.h"
#include "rc_play.h"
#include "rc_player.h"

#include "highway.h"
#include "player_info.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define NEAR(a, b) ((a) - (b) < 1e-3f && (b) - (a) < 1e-3f)

// --- the runtime -------------------------------------------------------------------------------------------------
uint64_t rc_slide;
const int rc_guest_ptr_size = 8;
const char *rc_target(void) { return "test"; }
void *rc_guest_alloc(size_t n) { return calloc(1, n); }
static int keep_all;
int rs_mods_env_on(const char *name, int dflt) { return !strcmp(name, "RS_MODS_SAVE_ALTERED") ? keep_all : dflt; }
static struct { const char *name; rc_hook_pre_fn pre; rc_hook_post_fn post; void *user; int order; } hooks[64];
static int nhooks;
int rc_hook_add_order(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order) {
  CHECK(nhooks < 64);
  int k = nhooks++;
  for (; k > 0 && hooks[k - 1].order > order; k--) hooks[k] = hooks[k - 1];
  hooks[k].name = name, hooks[k].pre = pre, hooks[k].post = post, hooks[k].user = user, hooks[k].order = order;
  return 0;
}
// The game calls NAME: the hooks before, the body unless one took the call, the hooks after when it ran
static uint64_t stack[8];
static int call(const char *name, rc_ctx *c, void (*body)(rc_ctx *)) {
  const uint64_t sp = c->r[4] = (uint64_t)(uintptr_t)stack;
  for (int k = 0; k < nhooks; k++) {
    if (strcmp(hooks[k].name, name) || !hooks[k].pre) continue;
    c->r[4] = sp;
    if (hooks[k].pre(c, hooks[k].user)) return 1;
  }
  if (body) body(c);
  for (int k = 0; k < nhooks; k++)
    if (!strcmp(hooks[k].name, name) && hooks[k].post) hooks[k].post(c, hooks[k].user);
  return 0;
}
static void setf(rc_ctx *c, int k, float f) { memset(&c->x[k], 0, sizeof c->x[k]), memcpy(&c->x[k], &f, 4); }
static float getf(const rc_ctx *c, int k) { float f; memcpy(&f, &c->x[k], 4); return f; }

// --- the game's memory --------------------------------------------------------------------------------------------
enum { G_PLAYER = 0xc, G_TIME = 0x10, G_SONG = 0x18, G_LEVELS = 0x20, G_LIVE = 0x28, G_SIZE = 0x60,
       N_TIME = 0xc, N_STRING = 0x10, N_FRET = 0x11, N_CHORD = 0x14, N_ITERATION = 0x20, N_SUSTAIN = 0x3c, N_SIZE = 0x40,
       O_NOTE = 8, O_TIME = 0x10, O_EARLY = 0x14, O_LATE = 0x18, O_FROM = 0x1c, O_TO = 0x20, O_TEST_FROM = 0x24,
       O_TEST_TO = 0x28, O_MISSED = 0x2c, O_GEMS = 0x30, O_SIZE = 0x40, GEM_NAMED = 5, GEM_ENTITY = 0x18, NODE_PLACE = 8 + 36, GEM_SIZE = 0x20,
       C_NOTE = 0, C_STRING = 8, CAM_PLACE = 0x40, CAM_PORT = 0x60, REC_REFS = 0, REC_CAMERA = 8,
       S_LEVELS = 0, S_PHRASES = 0x18, S_ITERATIONS = 0x30, S_TUNING = 0x48, S_CAPO = 0x58, S_SIZE = 0x60, T_ROWS = 8, R_SIZE = 0x40, R_LEVEL = 4 };
static const struct { const char *name; int32_t v; } offs[] = {
    {"song_part_player", G_PLAYER}, {"song_part_time", G_TIME}, {"tone_session_song", G_SONG},
    {"song_game_levels", G_LEVELS}, {"song_game_live", G_LIVE}, {"std_vector_begin", 0}, {"std_vector_end", 8},
    {"judged_note_chart", O_NOTE}, {"live_note_time", O_TIME}, {"sng_note_mask", 0}, {"sng_note_time", N_TIME},
    {"sng_note_string", N_STRING}, {"sng_note_fret", N_FRET}, {"sng_note_chord", N_CHORD},
    {"sng_note_iteration", N_ITERATION}, {"sng_note_sustain", N_SUSTAIN}, {"sng_note_size", N_SIZE},
    {"sng_song_levels", S_LEVELS}, {"sng_song_phrases", S_PHRASES}, {"sng_song_iterations", S_ITERATIONS},
    {"sng_level_size", 0x20}, {"sng_phrase_size", 0x2c}, {"sng_phrase_most", 4}, {"sng_iteration_size", 0x18},
    {"sng_iteration_phrase", 0}, {"sng_iteration_time", 4}, {"level_table_rows", T_ROWS}, {"level_row_size", R_SIZE},
    {"level_row_level", R_LEVEL}, {"live_note_early", O_EARLY}, {"live_note_late", O_LATE}, {"live_note_from", O_FROM},
    {"live_note_to", O_TO}, {"live_note_test_from", O_TEST_FROM}, {"live_note_test_to", O_TEST_TO},
    {"live_note_missed_at", O_MISSED}, {"live_note_gems", O_GEMS}, {"gem_off", 0}, {"frustum_offset", 0x20}, {"colours_rgb", 0x100}, {"learned_game", 0x10}, {"finger_marks_game", 8}, {"gem_entity", GEM_ENTITY}, {"gem_fades_by_name", GEM_NAMED}, {"entity_flags", 0}, {"entity_root_node", 8}, {"ni_flags", 4}, {"ni_local_rotate", 8}, {"ni_local_scale", 56},
    {"note_colour_note", C_NOTE}, {"note_colour_string", C_STRING}, {"note_colour_state", 0xc}, {"note_colour_by_row", 0x10}, {"note_colour_row", 0x14},
    {"ni_world_translate", CAM_PLACE}, {"camera_port", CAM_PORT}, {"camera_service_id", 77}, {"service_find_slot", 3},
    {"object_query_slot", 4}, {"sng_song_tuning", S_TUNING}, {"sng_song_capo", S_CAPO}, {"camera_record_refs", REC_REFS}, {"camera_record_camera", REC_CAMERA},
    {"detection_service_detector", 0x18}, {"detector_detection", 8}, {"detection_instrument", 0}, {"detection_note", 4}, {"detection_note_bass", 8},
    {"scene_pipeline", 8}, {"scene_split", 0x10}, {"scene_camera_one", 0x18}};
int64_t rc_off(const char *name) {
  for (size_t k = 0; k < sizeof offs / sizeof *offs; k++) if (!strcmp(name, offs[k].name)) return offs[k].v;
  return RC_NO_OFF;
}
static char colours[0x100 + 2 * 28 * 6 * 8], *manager = colours;
// The note detectors: Player 1's in the service, another's asked for by its input, as its detector (the Mac) or its detection
static char *detections, service_[0x20], detector[2][0x10];
static int32_t detection[2][3];
static const char *lookup = "play_detect_input";
uint64_t rc_addr(const char *name) {
  if (!strcmp(name, "detection_service")) return (uint64_t)(uintptr_t)&detections;
  if (!strcmp(name, "play_detect_input") || !strcmp(name, "play_get_detection")) return !strcmp(name, lookup);
  if (!strcmp(name, "game_color_manager")) return (uint64_t)(uintptr_t)&manager;
  return !strcmp(name, "string_colour_at") || !strcmp(name, "entity_set_visible") || !strcmp(name, "player_instrument") || !strcmp(name, "input_mode");
}
int rc_mid_add_order(const char *name, rc_mid_fn fn, void *user, int order) { (void)name, (void)fn, (void)user, (void)order; return -1; }
int rc_mid_is_none(int point) { (void)point; return 1; }
int rc_mid_value(int point, const char *v) { (void)point, (void)v; return -1; }
uint64_t rc_mid_get(const rc_mid_frame *f, int v) { (void)f, (void)v; return 0; }
static rc_game_fn on_game;
int rc_game_on(uint32_t kinds, rc_game_fn fn, void *user) {
  CHECK(kinds == (RC_GAME_SONG_START | RC_GAME_NOTE) && !user);
  on_game = fn;
  return 0;
}

// chart_edit.c's, and song_chart.c's part of it
static const char *changed_song;
int rs_chart_changed(const char *song_) { return song_ && song_ == changed_song; }
int rs_chart_start(void) { return 0; }
void rs_chart_note(const char *p, rc_note *n) {
  memset(n, 0, sizeof *n);
  memcpy(&n->mask, p, 4), memcpy(&n->time, p + N_TIME, 4), memcpy(&n->sustain, p + N_SUSTAIN, 4);
  n->string = (int8_t)p[N_STRING], n->fret = (int8_t)p[N_FRET];
}

static char games[2][G_SIZE], song[2][S_SIZE], levels[4 * 0x20], phrases[2 * 0x2c], iterations[3 * 0x18],
    table[2][0x20], rows[2][3 * R_SIZE], notes[4][N_SIZE], track[2][16];
static void putf(char *at, float f) { memcpy(at, &f, 4); }
static void puti(char *at, int32_t v) { memcpy(at, &v, 4); }
static float getf_at(const char *at) { float v; memcpy(&v, at, 4); return v; }
static int32_t geti(const char *at) { int32_t v; memcpy(&v, at, 4); return v; }
static void vec(char *at, char *first, size_t n) { *(char **)at = first, *(char **)(at + 8) = first + n; }
static void put_note(char *p, float time, int string, int fret, int iteration, uint32_t mask) {
  memset(p, 0, N_SIZE), memcpy(p, &mask, 4), putf(p + N_TIME, time), puti(p + N_ITERATION, iteration);
  p[N_STRING] = (char)string, p[N_FRET] = (char)fret;
}
static void build(void) {
  puti(phrases + 4, 3), puti(phrases + 0x2c + 4, 1);
  puti(iterations, 0), putf(iterations + 4, 0);
  puti(iterations + 0x18, 1), putf(iterations + 0x18 + 4, 10);
  puti(iterations + 0x30, 0), putf(iterations + 0x30 + 4, 20);
  for (int p = 0; p < 2; p++) {
    vec(song[p] + S_LEVELS, levels, sizeof levels), vec(song[p] + S_PHRASES, phrases, sizeof phrases);
    vec(song[p] + S_ITERATIONS, iterations, sizeof iterations);
    vec(table[p] + T_ROWS, rows[p], sizeof rows[p]);
    for (int k = 0; k < 3; k++) puti(rows[p] + k * R_SIZE + R_LEVEL, 2 - k % 2);
    puti(games[p] + G_PLAYER, p);
    *(char **)(games[p] + G_SONG) = song[p], *(char **)(games[p] + G_LEVELS) = table[p];
  }
  for (int k = 0; k < 4; k++) put_note(notes[k], 2 + (float)k, k, 5 + k, 0, 0);
}

// --- the game's functions ------------------------------------------------------------------------------------------
static void body_seconds(rc_ctx *c) { setf(c, 0, 2); }
static void body_point(rc_ctx *c) {
  float *out = (float *)(uintptr_t)c->r[2];
  out[0] = (float)(c->r[6] & 0xff), out[1] = 0, out[2] = 480 * getf(c, 0);
}
static const char *made_of;
static char made[O_SIZE];
static void body_make(rc_ctx *c) {  // as the game sets one up: its note, its time, and when it can be hit
  made_of = (const char *)(uintptr_t)c->r[2], c->r[0] = (uint64_t)(uintptr_t)made;
  float t;
  memcpy(&t, made_of + N_TIME, 4);
  *(const char **)(made + O_NOTE) = made_of;
  putf(made + O_TIME, t), putf(made + O_EARLY, -.1f), putf(made + O_LATE, .2f), putf(made + O_FROM, t - .1f);
  putf(made + O_TEST_FROM, t - .1f), putf(made + O_TO, t + 1.2f), putf(made + O_TEST_TO, t + 1.2f), putf(made + O_MISSED, t + 1.2f);
}
static int body_levels_seen[3], saved, core_saw[3];
static uint32_t spawn_box;
static char box[GEM_SIZE];
static int call(const char *name, rc_ctx *c, void (*body)(rc_ctx *));
static void body_gem(rc_ctx *c) { *(uint64_t *)(box + GEM_ENTITY) = 0xe4, c->r[0] = (uint64_t)(uintptr_t)box; }
// (the game makes the first phrase easier as it works them out)
static void body_core(rc_ctx *c) {
  (void)c;
  for (int k = 0; k < 3; k++) core_saw[k] = geti(rows[0] + k * R_SIZE + R_LEVEL);
  puti(rows[0] + R_LEVEL, 1);
}
static void body_spawn(rc_ctx *c) {
  for (int k = 0; k < 3; k++) body_levels_seen[k] = geti(rows[geti((char *)(uintptr_t)c->r[7] + G_PLAYER)] + k * R_SIZE + R_LEVEL);
  rc_ctx g = {0};
  g.r[6] = spawn_box;
  if (spawn_box) call("gem_add", &g, body_gem);
}
static void body_save(rc_ctx *c) { (void)c; saved++; }
static int heard;
static void body_hit(rc_ctx *c) { c->r[0] = 0xffffff00u | (unsigned)heard; }

static int coloured_as;
static void body_colour(rc_ctx *c) { coloured_as = ((char *)(uintptr_t)c->r[7])[C_STRING]; }

// the camera's service, and one camera
static char camera[0x80], record[0x10];
static uint64_t camera_id = 0x1234500000001ull;
static int shown[16], shows, copies;
static char pipe_[0x20], *holder[2] = {NULL, pipe_};  // the scene's pipeline, and what holds it
static char learned[0x20];
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) {
  if (!strcmp(name, "player_instrument")) return a[0] == 1 ? 2 : a[0] ? 0xff : 1;
  if (!strcmp(name, "input_mode")) return 0xab00 + (a[0] == 1 ? 3 : 4);
  if (!strcmp(name, "service_manager")) return 0x700;
  if (!strcmp(name, "play_detect_input")) { CHECK(a[0] == 2 && n == 1); return (uint64_t)(uintptr_t)detector[1]; }
  if (!strcmp(name, "play_get_detection")) { CHECK(a[0] == 2 && n == 1); return (uint64_t)(uintptr_t)detection[1]; }
  if (!strcmp(name, "service_manager_holder")) return (uint64_t)(uintptr_t)holder;
  if (!strcmp(name, "entity_set_visible")) { CHECK(n == 2); shown[a[0] & 15] = (int)a[1], shows++; return 0; }
  if (!strcmp(name, "level_copy")) { CHECK(a[0] == (uint64_t)(uintptr_t)learned && n == 1); copies++; return 0; }
  CHECK(!strcmp(name, "camera_find") && n == 3 && a[1] == 0x900);
  if (*(uint64_t *)(uintptr_t)a[2] != camera_id) return 0;
  record[REC_REFS]++;
  *(char **)(uintptr_t)a[0] = record;
  return 0;
}
uint64_t ov_vcall_n(uint64_t self, int slot, const uint64_t *a, int n) {
  if (self == 0x700) { CHECK(slot == 3 && n == 2 && a[1] == 77); return 0x800; }
  CHECK(self == 0x800 && slot == 4 && n == 3 && a[1] == 77);
  *(uint64_t *)(uintptr_t)a[2] = 0x900;
  return 1;
}
static float sides_given[4];
static void body_frustum(rc_ctx *c) { memcpy(sides_given, (void *)(uintptr_t)c->r[6], sizeof sides_given); }
static float moved_up;
static void set_frustum(void *of, float half) {
  static float f[13];
  f[8] = moved_up;
  f[0] = f[3] = -half, f[1] = f[2] = half;
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)of, c.r[6] = (uint64_t)(uintptr_t)f;
  CHECK(!call("camera_set_frustum", &c, body_frustum));
}

static float seconds_of(int player) {
  rc_ctx c = {0};
  c.r[7] = 0x500, c.r[6] = (uint64_t)player;
  CHECK(!call("highway_seconds", &c, body_seconds));
  return getf(&c, 0);
}
static void point(int player, int fret, float at, float out[3]) {
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)track[player], c.r[6] = 0xabcdef00u | (unsigned)fret, c.r[2] = (uint64_t)(uintptr_t)out;
  setf(&c, 0, at);
  CHECK(!call("highway_point", &c, body_point));
}
static float scaled = -1, faded = -1, named = -1;
static char entity[2][16], node[2][64];  // two gems' things in the scene, and their nodes
static void show(int k, int on) { *(uint32_t *)entity[k] = 1, *(char **)(entity[k] + 8) = node[k], *(uint16_t *)(node[k] + 4) = !on; }
#define ENTITY(k) ((uint64_t)(uintptr_t)entity[k])
uint64_t rc_call_name_f(const char *name, const uint64_t *a, int n, uint32_t floats) {
  if (!strcmp(name, "entity_set_scale")) { CHECK((a[0] == ENTITY(0) || a[0] == ENTITY(1)) && a[1] == 1 && n == 3 && floats == 4); memcpy(node[a[0] == ENTITY(1)] + 56, &a[2], 4); return memcpy(&scaled, &a[2], 4), 0; }
  if (!strcmp(name, "entity_set_alpha")) { CHECK(a[0] == ENTITY(0) && n == 2 && floats == 2); return memcpy(&faded, &a[1], 4), 0; }
  if (!strcmp(name, "entity_set_float")) { CHECK((a[0] == ENTITY(0) || a[0] == ENTITY(1)) && n == 3 && floats == 4 && !strcmp((char *)(uintptr_t)a[1], "g_alphaFade")); return memcpy(&named, &a[2], 4), 0; }
  CHECK(!strcmp(name, "highway_point") && n == 4 && floats == 8);
  float at;
  memcpy(&at, &a[3], 4);
  rc_ctx c = {0};
  c.r[7] = a[0], c.r[6] = a[1], c.r[2] = a[2], setf(&c, 0, at);
  call(name, &c, body_point);
  return 0;
}
static const char *make(int player, char *note) {  // the note the game's object is made of; NULL for none
  rc_ctx c = {0};
  c.r[7] = 0x600, c.r[6] = (uint64_t)(uintptr_t)games[player], c.r[2] = (uint64_t)(uintptr_t)note;
  if (call("highway_make_note", &c, body_make)) { CHECK(c.r[0] == 0 && c.r[4] == (uint64_t)(uintptr_t)stack + 8); return NULL; }
  return made_of;
}
static int hit(int player, char *object) {
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)games[player], c.r[6] = (uint64_t)(uintptr_t)object;
  CHECK(!call("note_is_hit", &c, body_hit));
  return (int)(c.r[0] & 0xff);
}
static void frame(void) { rc_ctx c = {0}; call("game_frame", &c, NULL); }
static void between_songs(void) { for (int k = 0; k < 40; k++) frame(); }
static float placed[3];
static char *placing_object;
static int placing_player;
static void body_one(rc_ctx *c) { (void)c; point(placing_player, 7, 0.5f, placed); }
static void body_place(rc_ctx *c) {
  (void)c;
  rc_ctx one = {0};
  one.r[7] = (uint64_t)(uintptr_t)placing_object, one.r[6] = (uint64_t)(uintptr_t)games[placing_player];
  if (placing_object) call("highway_place_note", &one, body_one);
}
static void place(int player, char *object, float time) {
  putf(games[player] + G_TIME, time);
  placing_object = object, placing_player = player;
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)games[player];
  call("highway_place", &c, body_place);
}
static void spawn(int player, float from, float to) {
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)games[player], setf(&c, 0, from), setf(&c, 1, to);
  call("highway_spawn", &c, body_spawn);
}
static void save(void) { rc_ctx c = {0}; call("level_save", &c, body_save); }

// --- the mods ---------------------------------------------------------------------------------------------------------
static int views;
static uint32_t hide_more;
static void half(rc_highway *h, void *user) { (void)user, views++; if (h->player == 1) h->seconds /= 2, h->length = 2, h->hide = RC_HIDE_BEATS | RC_HIDE_LANE_LIGHT; else h->hide = hide_more; }
static void up(rc_spot *s, void *user) {
  float in[3];
  s->pos[1] += *(float *)user;
  CHECK(s->fret == 7 || s->fret == 3);
  if (s->fret == 7) CHECK(!rc_highway_spot(s->player, 3, 0, in) && in[0] == 3 && in[1] == 0);  // asked from here: the game's own
}
static rc_look now;
static rc_live looked;
static void look(const rc_live *n, rc_look *l, void *user) { (void)user; looked = *n; *l = now; }
static int say, asked;
static int on_spawn(rc_live *n, void *user) {
  (void)user, asked++;
  CHECK(n->id == 0 && n->size == sizeof *n);
  if (say == RC_NOTE_CHANGED) n->note.fret = 12, n->note.string = 1, n->note.sustain = 0.5f;
  return say;
}
static void wider(const rc_live *n, rc_window *w, void *user) {
  (void)user;
  CHECK(n->id && NEAR(w->early, .1f) && NEAR(w->late, .2f));
  w->early = .3f, w->late = .25f;
}
static float nearer, zoom = 1, area[4] = {0, 0, 1, 1};
static void see(rc_camera *c, void *user) { (void)user; CHECK(c->player == 0); c->pos[2] += nearer, c->zoom *= zoom; memcpy(c->area, area, sizeof area); }
static int first(const rc_live *n, int h, void *user) { (void)n, (void)user; return h; }
static int all(const rc_live *n, int h, void *user) { (void)user; return h || n->player == 0; }
static int easy(int player, int phrase, int level, int most, void *user) {
  (void)user, (void)phrase, (void)level;
  return player == 0 ? 0 : most + 5;
}

// the strings' colours: one table for everybody
static float table_rgb[2][28][6][3], colour_got[3];
static int colours_asked;
static void body_string(rc_ctx *c) { memcpy(colour_got, table_rgb[0][c->r[2]][c->r[1]], sizeof colour_got); }
static float string_of(int player, int kind, int string) {
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)colours, c.r[6] = (uint64_t)player, c.r[2] = (uint64_t)kind, c.r[1] = (uint64_t)string;
  call("string_colour", &c, body_string);
  return colour_got[1];
}
static void green(rc_colours *c, void *user) {
  (void)user, colours_asked++;
  CHECK(c->size == sizeof *c);
  if (c->player == 1) c->rgb[RC_COLOUR_STRING][2][1] += .5f;
}
static void colours_table(void) {
  for (int k = 0; k < 2 * 28 * 6; k++) (&table_rgb[0][0][0])[k][1] = (float)k / 1000, ((float (**)[3])(colours + 0x100))[k] = &(&table_rgb[0][0][0])[k];
}
static void colours_test(void) {
  CHECK(colours_asked == 8 && string_of(0, 1, 2) == .008f && string_of(1, 1, 2) == .508f && string_of(1, 1, 3) == .009f);
  CHECK(string_of(0, 1, 2) == .008f && string_of(3, 1, 2) == .008f && string_of(1, 1, 2) == .508f);
  frame();
  CHECK(table_rgb[0][1][2][1] == .008f && colours_asked == 8);  // the game's own are back
  table_rgb[0][1][2][1] = .25f;  // another mod's, or the game's new ones
  CHECK(string_of(1, 1, 2) == .508f);
  frame(), table_rgb[0][1][2][1] = .25f, frame();
  CHECK(colours_asked == 16 && string_of(1, 1, 2) == .75f && string_of(0, 1, 2) == .25f);
  rc_highway_colours_changed(), frame();
  CHECK(colours_asked == 24);
}

// --- each call alone: a mod that uses one of them has to have all that it relies on ------------------------------------
static void none(rc_highway *h, void *user) { (void)h, (void)user; }
static void ready(char *object) {
  frame();
  *(char **)(object + O_NOTE) = notes[0], putf(object + O_TIME, 2);
  place(0, object, 1), place(1, object, 1);
}
static void alone_on(char *object) {
  float at[3];
  CHECK(!rc_highway_on(half, NULL));
  ready(object);
  CHECK(seconds_of(1) == 1);
  place(1, object, 1);
  CHECK(placed[2] == 480);  // twice the length
  CHECK(!rc_highway_spot(0, 3, 0, at) && at[0] == 3);
}
static void alone_spot(char *object) {
  float at[3];
  CHECK(!rc_highway_on(none, NULL));
  ready(object);
  CHECK(!rc_highway_spot(0, 3, 0, at) && at[0] == 3);
  CHECK(rc_highway_spot(0, 0, 0, at) == -1 && rc_highway_spot(0, 25, 0, at) == -1 && !rc_highway_spot(0, 24, 0, at));
}
static void alone_follow(char *object) {
  float at[3];
  rc_live n[4];
  static char *list[1];
  CHECK(!rc_highway_follow());
  ready(object);
  CHECK(!rc_highway_spot(1, 3, 0, at) && at[0] == 3);
  list[0] = object, vec(games[0] + G_LIVE, (char *)list, sizeof list);
  CHECK(rc_notes_live(0, n, 4) == 1 && n[0].note.fret == 5);
}
static void alone_look(char *object) {
  now = (rc_look){.move = {1, 2, 3}, .scale = 1, .alpha = 1};
  CHECK(!rc_note_on_look(look, NULL));
  ready(object);
  CHECK(placed[0] == 8 && placed[1] == 2);
}
static void alone_judge(char *object) {
  rc_live n[4];
  CHECK(!rc_note_on_judge(all, NULL));
  ready(object);
  CHECK(rc_notes_live(0, n, 4) >= 0 && rs_player_game(0) == games[0]);
}
static void alone(void (*test)(char *)) {
  static char object[O_SIZE];
  int status;
  fflush(NULL);
  const pid_t child = fork();
  if (!child) test(object), exit(0);
  CHECK(child > 0 && waitpid(child, &status, 0) == child && !status);
}

int main(void) {
  build(), colours_table();
  alone(alone_on), alone(alone_spot), alone(alone_follow), alone(alone_look), alone(alone_judge);
  float lift = 3;
  CHECK(!rs_player_song(0) && !rs_player_game(0));
  CHECK(!rc_highway_on(half, NULL) && !rc_highway_on_colours(green, NULL) && !rc_highway_on_spot(up, &lift) && !rc_note_on_look(look, NULL));
  CHECK(!rc_note_on_spawn(on_spawn, NULL) && !rc_note_on_judge(first, NULL) && !rc_play_on_level(easy, NULL));
  CHECK(rc_highway_on(NULL, NULL) == -1 && !rc_note_on_judge(all, NULL));

  // each player's chart, by the game that has it
  static char object[2][O_SIZE];
  frame();
  *(char **)(object[0] + O_NOTE) = notes[0], putf(object[0] + O_TIME, 2);
  place(0, object[0], 1), place(1, NULL, 1);
  CHECK(rs_player_song(0) == song[0] && rs_player_song(1) == song[1] && !rs_player_song(2) && !rs_player_song(-1));

  // speed: one player's alone, asked once a frame; the length goes into where things are drawn
  frame(), views = 0;
  CHECK(seconds_of(0) == 2 && seconds_of(1) == 1 && seconds_of(1) == 1 && views == 2);
  place(0, object[0], 1);
  CHECK(placed[0] == 7 && placed[1] == 3 && placed[2] == 240 && looked.player == 0 && looked.kind == RC_LIVE_NOTE);
  CHECK(looked.id && NEAR(looked.at, 0.5f) && looked.note.fret == 5 && looked.phrase == 0);
  uint32_t id = looked.id;
  *(char **)(object[1] + O_NOTE) = notes[1], putf(object[1] + O_TIME, 3);
  place(1, object[1], 1);
  CHECK(placed[2] == 480 && looked.player == 1 && looked.id != id && NEAR(looked.at, 2));

  // a look: moved, hidden; and the same note keeps its number, another in its memory gets a new one
  now = (rc_look){.move = {1, 2, 3}, .scale = 1, .alpha = 1};
  place(0, object[0], 1);
  CHECK(placed[0] == 8 && placed[1] == 5 && placed[2] == 243 && looked.id == id);
  now = (rc_look){.hide = 1, .scale = 1, .alpha = 1};
  place(0, object[0], 1);
  CHECK(placed[1] < -9000);
  // its colour: another string's while the game works it out
  char colour[0x20] = {0};
  *(char **)(colour + C_NOTE) = object[0], colour[C_STRING] = 2;
  now = (rc_look){.as_string = 4, .scale = 1, .alpha = 1};
  place(0, object[0], 1);
  rc_ctx col = {0};
  col.r[7] = (uint64_t)(uintptr_t)colour;
  CHECK(!call("note_colour", &col, body_colour) && coloured_as == 4 && colour[C_STRING] == 2);
  now = (rc_look){.as_string = -1, .scale = 1, .alpha = 1, .row = .75f};
  place(0, object[0], 1);
  CHECK(!call("note_colour", &col, body_colour) && coloured_as == 2 && !colour[0xc]);  // not one of the picture's
  colour[0x10] = 1;
  CHECK(!call("note_colour", &col, body_colour) && geti(colour + 0xc) == 1 && getf_at(colour + 0x14) == .75f);
  now.row = -1, puti(colour + 0xc, 2), place(0, object[0], 1);
  CHECK(!call("note_colour", &col, body_colour) && geti(colour + 0xc) == 2);
  // where its first gem is drawn
  static char gem[2 * GEM_SIZE], *gems_[2] = {gem, gem + GEM_SIZE};
  *(uint64_t *)(gem + GEM_ENTITY) = ENTITY(0), *(uint64_t *)(gem + GEM_SIZE + GEM_ENTITY) = ENTITY(1);
  putf(node[0] + 56, 1), putf(node[1] + 56, 1), show(0, 0), show(1, 1), putf(node[0] + NODE_PLACE, 11), putf(node[0] + NODE_PLACE + 8, 13), putf(node[1] + NODE_PLACE, 17);
  CHECK(!looked.placed);
  vec(object[0] + O_GEMS, (char *)gems_, sizeof gems_);
  place(0, object[0], 1);
  CHECK(looked.placed && looked.pos[0] == 17);  // the first that is shown
  show(0, 1), place(0, object[0], 1);
  CHECK(looked.placed && looked.pos[0] == 11 && looked.pos[2] == 13);
  show(0, 0), show(1, 0), place(0, object[0], 1);
  CHECK(!looked.placed);
  // its size and fade: only what is changed is written, and written back once
  show(0, 1), gem[GEM_SIZE + GEM_NAMED] = 1;
  place(0, object[0], 1);
  CHECK(scaled == -1 && faded == -1);
  now.scale = 2, now.alpha = .5f, place(0, object[0], 1);
  CHECK(scaled == 2 && faded == .5f && named == .5f);
  now.scale = 1, now.alpha = .25f, show(0, 0), show(1, 1), scaled = -1;
  vec(object[0] + O_GEMS, (char *)&gems_[1], 8);
  now.scale = 1, place(0, object[0], 1);
  CHECK(named == .25f && faded == .5f);  // (it has the one kind alone)
  show(0, 1), vec(object[0] + O_GEMS, (char *)gems_, 8);
  now.alpha = 1, scaled = -1, place(0, object[0], 1);
  CHECK(faded == 1 && scaled == -1);
  // times the size the game gave it: held, followed when the game gives it another, and put back, on a hidden one too
#define SIZE_OF(k) getf_at(node[k] + 56)
  vec(object[0] + O_GEMS, (char *)gems_, sizeof gems_), show(1, 0), putf(node[0] + 56, 3), putf(node[1] + 56, 5);
  now.scale = 2, place(0, object[0], 1), frame(), place(0, object[0], 1);
  CHECK(SIZE_OF(0) == 6 && SIZE_OF(1) == 10);
  putf(node[0] + 56, 4), place(0, object[0], 1);
  CHECK(SIZE_OF(0) == 8 && SIZE_OF(1) == 10);
  now.scale = 1, place(0, object[0], 1);
  CHECK(SIZE_OF(0) == 4 && SIZE_OF(1) == 5);
  vec(object[0] + O_GEMS, (char *)gems_, 8);
  *(char **)(object[0] + O_NOTE) = notes[2], putf(object[0] + O_TIME, 4);
  place(0, object[0], 1);
  CHECK(looked.id != id && looked.note.fret == 7);
  static char beat[O_SIZE];
  putf(beat + O_TIME, 1.5f);
  place(0, beat, 1);
  CHECK(looked.kind == RC_LIVE_BEAT && looked.note.time == 1.5f && looked.phrase == -1 && NEAR(looked.at, 0.25f));

  // a place on the highway as the mods have it, and who is there
  float at[3];
  CHECK(!rc_highway_spot(1, 3, 0.25f, at) && at[0] == 3 && at[1] == 3 && at[2] == 240 && rc_highway_spot(2, 3, 0, at) == -1);
  char *live[4] = {object[0], NULL, beat, NULL};
  vec(games[0] + G_LIVE, (char *)live, sizeof live);
  rc_live got[4];
  CHECK(rc_notes_live(0, got, 4) == 2 && got[0].note.fret == 7 && got[1].kind == RC_LIVE_BEAT && rc_notes_live(0, got, 1) == 1);
  CHECK(!rc_notes_live(1, got, 4) && !rc_play_altered());

  // new notes: kept, left out, changed. Asked once while the game asks again and again
  frame(), say = RC_NOTE_KEEP;
  CHECK(make(0, notes[0]) == notes[0] && asked == 1 && !rc_play_altered());
  save();
  CHECK(saved == 1);
  say = RC_NOTE_LEAVE_OUT;
  for (int k = 0; k < 5; k++, frame()) CHECK(!make(0, notes[1]));
  CHECK(asked == 2 && rc_play_altered());
  CHECK(make(1, notes[0]) == NULL && asked == 3);  // the other player's is another
  say = RC_NOTE_CHANGED;
  const char *copy = make(0, notes[2]);
  CHECK(copy && copy != notes[2] && copy[N_FRET] == 12 && copy[N_STRING] == 1 && notes[2][N_FRET] == 7);
  CHECK(rs_note_original(copy) == notes[2] && rs_note_original(notes[2]) == notes[2] && make(0, notes[2]) == copy);
  save();
  CHECK(saved == 1);  // what is learned in it isn't kept
  keep_all = 1, save(), keep_all = 0;
  CHECK(saved == 2);

  // when it can be hit, with the tail as it was
  say = RC_NOTE_KEEP;
  CHECK(!rc_note_on_window(wider, NULL));
  put_note(notes[3], 5, 3, 3, 0, 0);
  CHECK(make(0, notes[3]) == notes[3]);
  float got_[7];
  for (int k = 0; k < 7; k++) memcpy(&got_[k], made + O_EARLY + 4 * k - (k > 6 ? 4 : 0), 4);
  CHECK(NEAR(got_[0], -.3f) && NEAR(got_[1], .25f) && NEAR(got_[2], 4.7f) && NEAR(got_[3], 6.25f));
  CHECK(NEAR(got_[4], 4.7f) && NEAR(got_[5], 6.25f) && NEAR(got_[6], 6.25f));

  // the lines of the beats and the lane light, of the player who is without
  rc_ctx b = {0};
  b.r[7] = 0x600, b.r[6] = (uint64_t)(uintptr_t)games[1];
  CHECK(call("highway_make_beat", &b, NULL) && b.r[0] == 0);
  b.r[6] = (uint64_t)(uintptr_t)games[0];
  CHECK(!call("highway_make_beat", &b, NULL));

  // judging: each gets what the one before said
  heard = 0;
  CHECK(hit(0, object[0]) == 1 && hit(1, object[1]) == 0);
  heard = 1;
  CHECK(hit(0, object[0]) == 1 && hit(1, object[1]) == 1);

  // levels: in the game's table for as long as the song goes on, and its own back while it works them out or saves them
#define LEVEL(p, k) geti(rows[p] + (k) * R_SIZE + R_LEVEL)
  *(char **)(learned + 0x10) = games[0];
  rc_ctx l = {0};
  l.r[7] = (uint64_t)(uintptr_t)learned;
  CHECK(!call("level_copy", &l, NULL));
  copies = 0, spawn(0, 5, 12);
  CHECK(body_levels_seen[0] == 0 && body_levels_seen[1] == 0 && copies == 1);
  spawn(0, 6, 13);
  CHECK(LEVEL(0, 0) == 0 && LEVEL(0, 1) == 0 && copies == 1);
  spawn(1, 12, 30);
  const int32_t theirs[3] = {LEVEL(1, 0), LEVEL(1, 1), LEVEL(1, 2)};
  CHECK(theirs[2] == 3);
  rc_ctx w = {0};
  CHECK(!call("level_core", &w, body_core));
  CHECK(core_saw[0] == 2 && core_saw[1] == 1 && core_saw[2] == 2 && LEVEL(0, 0) == 0 && LEVEL(1, 0) == theirs[0]);
  keep_all = 1, w = (rc_ctx){0};
  CHECK(!call("song_stats_save", &w, body_core) && core_saw[0] == 1 && core_saw[1] == 1);  // (the game's new one is kept)
  keep_all = 0, w = (rc_ctx){0};
  CHECK(call("level_save_phrases", &w, body_core) && call("score_attack_save", &w, body_core));
  puti(rows[0] + R_LEVEL, 2);

  // the parts of a guitar: off while they are hidden, back once, and no more once they went back
  uint64_t lent = 0xe3;
  rc_ctx g = {0};
  g.r[7] = (uint64_t)(uintptr_t)&lent, g.r[2] = 0, g.r[1] = 0x80;
  CHECK(!call("guitar_piece_on", &g, NULL));
  hide_more = RC_HIDE_FRETS | RC_HIDE_CHORD_NAMES | RC_HIDE_FINGERS | RC_HIDE_NEXT_NOTES | RC_HIDE_CHORD_BOXES | RC_HIDE_HITS;
  shows = 0, frame(), seconds_of(0), place(0, NULL, 6);
  CHECK(shows == 1 && !shown[3]);
  rc_ctx m = {0};
  m.r[6] = (uint64_t)(uintptr_t)games[0];
  CHECK(call("chord_name_make", &m, NULL));
  CHECK(!call("highway_fret_number", (m.r[6] = (uint64_t)(uintptr_t)games[0], &m), NULL));
  CHECK(call("next_note_marks", (m.r[7] = (uint64_t)(uintptr_t)games[0], &m), NULL));
  char *marks[2] = {0, games[0]};
  m.r[7] = (uint64_t)(uintptr_t)marks, m.r[2] = 1;
  CHECK(call("finger_marks_show", &m, NULL));
  m.r[7] = (uint64_t)(uintptr_t)marks, m.r[2] = 0;
  CHECK(!call("finger_marks_show", &m, NULL));  // those there go
  m.r[6] = (uint64_t)(uintptr_t)object[0];
  CHECK(call("hit_feedback", &m, NULL));
  spawn_box = 0x9aeace20, spawn(0, 5, 12);
  CHECK(box[0] == 1 && !shown[4]);
  spawn_box = 0x1234, box[0] = 0, shown[4] = 7, spawn(0, 5, 12);
  CHECK(!box[0] && shown[4] == 7);
  spawn_box = 0, hide_more = 0;
  frame(), seconds_of(0), place(0, NULL, 6);
  CHECK(shown[3] == 1 && shows == 3);
  frame(), seconds_of(0), place(0, NULL, 6);
  CHECK(shows == 3);
  g.r[7] = 0, g.r[6] = 0, g.r[2] = 0x80;
  hide_more = RC_HIDE_FRETS;
  CHECK(!call("guitar_piece_set", &g, NULL));
  frame(), seconds_of(0), place(0, NULL, 6);
  CHECK(shows == 3);
  hide_more = 0, frame(), seconds_of(0);

  // who plays: by the profile, by the song, and by what was judged since it started
  rc_player who = {.size = sizeof who};
  static int16_t tuning[6] = {-2, 0, 0, 0, 0, 1};
  vec(song[0] + S_TUNING, (char *)tuning, sizeof tuning), song[0][S_CAPO] = 2, song[1][S_CAPO] = (char)0xff;
  CHECK(!rc_player_follow() && on_game && rc_players_playing() == 2 && rs_players_new() == 3 && !rs_players_new());
  rc_judged j = {.player = 0, .hit = 1, .counted = 1};
  rc_game_event e = {.size = sizeof e, .kind = RC_GAME_NOTE, .note = &j};
  on_game(&e, NULL), on_game(&e, NULL);
  j.hit = 0, on_game(&e, NULL);
  j.hit = 1, on_game(&e, NULL);
  j.counted = 0, on_game(&e, NULL);
  putf(games[0] + G_TIME, 12);
  CHECK(!rc_player_get(0, &who) && who.playing && who.instrument == 1 && who.input == -1 && who.strings == 6 && who.capo == 2);
  CHECK(who.tuning[0] == -2 && who.tuning[5] == 1 && who.hits == 3 && who.misses == 1 && who.streak == 1 && who.best == 2);
  CHECK(who.phrase == 1 && who.level == 0 && who.most == 1 && who.time == 12);  // (the level played at: a mod's)
  CHECK(!rc_player_get(1, &who) && who.instrument == 2 && who.input == RC_INPUT_DIRECT && !who.capo && !who.strings && !who.hits);
  CHECK(!rc_player_get(2, &who) && !who.playing && !who.instrument && rc_player_get(4, &who) == -1);
  rc_player small = {.size = 12, .strings = 77};
  CHECK(!rc_player_get(0, &small) && small.playing == 1 && small.strings == 77);
  // what is heard: a guitar's note for the one, a bass's for the other, none while a note ends
  CHECK(rc_player_heard(0) == -1);
  detections = service_, *(char **)(service_ + 0x18) = detector[0];
  for (int p = 0; p < 2; p++) *(char **)(detector[p] + 8) = (char *)detection[p], detection[p][1] = 64, detection[p][2] = 31;
  detection[0][0] = 1, detection[1][0] = 2;
  CHECK(rc_player_heard(0) == 64 && rc_player_heard(1) == 31);
  lookup = "play_get_detection";
  CHECK(rc_player_heard(1) == 31);
  detection[0][1] = 0xff, detection[1][2] = 0;
  CHECK(!rc_player_heard(0) && !rc_player_heard(1));
  CHECK(rc_player_heard(2) == -1 && rc_player_heard(-1) == -1 && rc_player_heard(4) == -1);
  e.kind = RC_GAME_SONG_START, on_game(&e, NULL);
  CHECK(!rc_player_get(0, &who) && !who.hits && !who.best);

  // the camera of the first player: changed from what the game had each time, and what is seen through it
  CHECK(!rc_highway_on_camera(see, NULL));
  rc_ctx part = {0};
  part.r[6] = (uint64_t)(uintptr_t)&camera_id, part.r[2] = 0xabc0001;
  CHECK(!call("song_camera", &part, NULL));
  *(char **)(record + REC_CAMERA) = camera, record[REC_REFS] = 1;
  float turn[9] = {0, 0, 1, 0, 1, 0, -1, 0, 0}, port[4] = {0, 1, 1, 0}, x, y;  // it looks along -z, x to the right
  memcpy(camera + CAM_PLACE - 36, turn, 36), putf(camera + CAM_PLACE + 8, 100), memcpy(camera + CAM_PORT, port, 16);
  nearer = -50, zoom = 2;
  const float spot_[3] = {5, 0, 0}, behind[3] = {0, 0, 200};
  *(int *)(pipe_ + 0x10) = 1;  // (a split screen: each part's camera is the one told)
  CHECK(rc_highway_project(0, spot_, &x, &y) == -1);
  for (int k = 0; k < 3; k++) {
    frame(), set_frustum(camera, .5f);
    CHECK(sides_given[1] == .25f && sides_given[3] == -.25f && *(float *)(camera + CAM_PLACE + 8) == 50 && record[REC_REFS] == 1);
  }
  CHECK(!rc_highway_project(0, spot_, &x, &y) && NEAR(x, .7f) && NEAR(y, .5f) && rc_highway_project(0, behind, &x, &y) == -1);
  moved_up = .5f, frame(), set_frustum(camera, .5f), moved_up = 0;  // the upper half of a split screen
  CHECK(!rc_highway_project(0, spot_, &x, &y) && NEAR(x, .7f) && NEAR(y, .25f));
  area[0] = .5f, frame(), set_frustum(camera, .5f);  // the right half: half as wide, and as high
  CHECK(!rc_highway_project(0, spot_, &x, &y) && NEAR(x, .85f) && NEAR(y, .5f));
  area[0] = 0, area[3] = .5f, moved_up = .5f, frame(), set_frustum(camera, .5f), moved_up = 0;
  CHECK(!rc_highway_project(0, spot_, &x, &y) && NEAR(x, .7f) && NEAR(y, .125f));
  area[3] = 1;
  nearer = 0, zoom = 1, frame(), set_frustum(camera, .5f);
  CHECK(sides_given[1] == .5f && *(float *)(camera + CAM_PLACE + 8) == 100);
  static char other[0x80];
  set_frustum(other, .5f);
  *(int *)(pipe_ + 0x10) = 0, zoom = 2, frame(), set_frustum(camera, .5f);  // one picture: the pipeline's, none yet
  CHECK(sides_given[1] == .5f);
  *(uint64_t *)(pipe_ + 0x18) = camera_id, frame(), set_frustum(camera, .5f);
  CHECK(sides_given[1] == .25f);
  zoom = 1;

  colours_test();

  // the song ends: nobody plays, and the next one isn't altered
  rc_ctx c = {0};
  for (int p = 0; p < 2; p++) c.r[7] = (uint64_t)(uintptr_t)games[p], call("song_play_end", &c, NULL);
  CHECK(rs_players_new() == 3 && !rc_players_playing());
  CHECK(!rs_player_song(0) && !rs_player_song(1) && rc_highway_spot(0, 3, 0, at) == -1);
  CHECK(rc_highway_project(0, spot_, &x, &y) == -1);
  between_songs(), place(0, NULL, 0);
  CHECK(!rc_play_altered());

  // a song altered by its chart alone: what is saved of it is saved after its end, and isn't
  int before = saved;
  changed_song = rs_player_song(0);
  c.r[7] = (uint64_t)(uintptr_t)games[0], call("song_play_end", &c, NULL), save();
  CHECK(!rs_player_song(0) && rc_play_altered() && saved == before);
  // (the game goes on placing the highway of a song that is over, and saves after that)
  for (int k = 0; k < 100; k++) frame(), place(0, NULL, 0);
  save();
  CHECK(!rs_player_song(0) && rc_play_altered() && saved == before);
  changed_song = NULL;
  between_songs(), place(0, NULL, 0), save();
  CHECK(!rc_play_altered() && saved == before + 1);
  // altered before the song's first frame: that song is, and the one after it isn't
  call("song_play_end", &c, NULL), rc_play_alter();
  between_songs(), place(0, NULL, 0), save();
  CHECK(rc_play_altered() && saved == before + 1);
  call("song_play_end", &c, NULL), save();
  CHECK(saved == before + 1);
  between_songs(), place(0, NULL, 0), save();
  CHECK(!rc_play_altered() && saved == before + 2);
  puts("highway: ok");
  return 0;
}
