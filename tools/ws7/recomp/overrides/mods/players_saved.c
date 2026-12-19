// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h): what they chose is there again in the next run.
// Written as a mod is (rc_mod.h), one source for every edition; it does something only where the switch is taken. With the switch unset no file is read or written and nothing here runs.
//
// The profiles of players 3 and 4 are read for them and written back by the game's code (players.c). What is not in
// a profile is kept here, in a small text file of our own, players.txt in the app's home (RS_NATIVE_HOME; Learn &
// Play's LP_HOME):
//
//     version=2
//     player3.profile=<a profile's name>      the last choice of each on the options page: who plays, and on which
//     player3.input=<an input's name>         input ("mic:" in front: as a microphone).
//                                             RS_MODS_PLAYER3_PROFILE, ..3_INPUT and the same of 4 win
//     [<a profile's name>]
//     GuitarVolume=80                         and by the profile, until the profile is written: the two volumes of
//     LeftHandGuitar=1                        the mixer and the OPTIONS below, by the profile's own names
//     <an arrangement's identity>=0.6 0.5 0.6 0.4 0 3     and what was played with it as player 3 or 4: the statistics
//                                             of a song the results use (players_results.c), in the game's order,
//                                             which the game keeps in no profile but its two players'
//
// An option is kept when a row of the page moved and it is another one after that, not as the profile has it: what
// the owner changes as Player 1 counts for the rest. It is put over the profile each time that is read for a player,
// and so is a volume (players_mixer.c), which makes the profile one to write; once it is written, the options and
// volumes kept here by it go (rs_players_saved_written). A file of an earlier run, with them, is read as before.
//
// The file is written twice a second at most, whole, beside the old one and then in its place. One that can't be
// read as the above is passed over, and written anew with the next change; one of a later version is left alone.
// Version 1 had no arrangements, and is read as it is.
#include <ctype.h>
#include <pthread.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define NAME RS_PLAYERS_NAME
#define FILE_NAME "players.txt"
#define VERSION 2
#define KEY 32        // a key's and a value's room
#define KEPT_MAX 4096  // lines of the file's: more than this is not a file of ours
#define SONGS_MAX 1024  // arrangements kept, of every profile together: the one kept longest goes for another
#define ID 32           // an arrangement's identity as text
#define FULL 100.0f

enum { PROFILE, INPUT, CHOICES };
static const char *const CHOICE[CHOICES] = {[PROFILE] = "profile", [INPUT] = "input"};
static char g_choice[RS_PLAYERS_MORE][CHOICES][NAME];  // empty: none

static struct kept { char profile[NAME], key[KEY], value[KEY]; } *g_kept;
static int g_n, g_room;
static struct song { char profile[NAME], id[ID + 1]; double v[RS_PLAYERS_STATS]; } *g_song;
static int g_songs, g_songs_room;
static int g_dirty, g_locked;  // to be written; never to be: a later version's

// The options of the page: the profile's key, what it holds, and what it can be (a text), or the most (a number)
enum { SWITCH, NUMBER, TEXT };
static const struct option { const char *key; int kind, most; const char *can[2]; } OPTIONS[] = {
    {"GuitarClass", TEXT, 0, {"Standard", "Bass"}},  // these three are the page's one row of the path, and go together
    {"Route", NUMBER, 2, {0}},
    {"GuitarSimulated", SWITCH, 1, {0}},
    {"LeftHandGuitar", SWITCH, 1, {0}},
    {"InvertGuitarStrings", SWITCH, 1, {0}},
    {"GuitarTypeMP", TEXT, 0, {"3+3", "6-IN-LINE"}},
    {"BassStyle", TEXT, 0, {"2+2", "4-IN-LINE"}},
    {"DDOverrideMax", SWITCH, 1, {0}},
};
#define PATH 3
#define N ((int)(sizeof OPTIONS / sizeof *OPTIONS))
static char g_seen[RS_PLAYERS_MORE][N][KEY];  // each player's, at the last look; empty: not there
static int g_moved[RS_PLAYERS_MORE];          // a row of the player's has moved since

// --- the file ----------------------------------------------------------------------------------------------
static int path_of(char *path, size_t n, const char *end) {
  const char *home = getenv(RS_G64() ? "RS_NATIVE_HOME" : "LP_HOME");
  return home && *home && (size_t)snprintf(path, n, "%s/%s%s", home, FILE_NAME, end) < n;
}

static struct kept *find(const char *profile, const char *key) {
  for (int i = 0; i < g_n; i++)
    if (!strcmp(g_kept[i].key, key) && !strcmp(g_kept[i].profile, profile)) return &g_kept[i];
  return NULL;
}

static const char *get(const char *profile, const char *key) {
  const struct kept *k = find(profile, key);
  return k ? k->value : NULL;
}

// A name that can be a line's: no control character in it
static int plain(const char *s) {
  size_t n = 0;
  for (; s[n]; n++)
    if (iscntrl((unsigned char)s[n])) return 0;
  return n > 0 && n < NAME;
}

static int put(const char *profile, const char *key, const char *value) {
  if (!plain(profile) || strlen(key) >= KEY || strlen(value) >= KEY) return 0;
  struct kept *k = find(profile, key);
  if (k && !strcmp(k->value, value)) return 1;
  if (!k) {
    if (g_n >= KEPT_MAX) return 0;
    if (g_n == g_room) {
      const int room = g_room ? 2 * g_room : 32;
      struct kept *more = realloc(g_kept, (size_t)room * sizeof *more);
      if (!more) return 0;
      g_kept = more, g_room = room;
    }
    k = &g_kept[g_n++];
    snprintf(k->profile, sizeof k->profile, "%s", profile);
    snprintf(k->key, sizeof k->key, "%s", key);
  }
  snprintf(k->value, sizeof k->value, "%s", value);
  g_dirty = 1;
  return 1;
}

// --- the songs ---------------------------------------------------------------------------------------------
static int is_id(const char *s) {
  return strlen(s) == ID && strspn(s, "0123456789ABCDEF") == ID;
}

static struct song *song_of(const char *profile, const char *id) {
  for (int i = 0; i < g_songs; i++)
    if (!memcmp(g_song[i].id, id, ID) && !strcmp(g_song[i].profile, profile)) return &g_song[i];
  return NULL;
}

int rs_players_saved_song(const char *profile, const char *id, double v[RS_PLAYERS_STATS]) {
  const struct song *s = song_of(profile, id);
  if (s) memcpy(v, s->v, sizeof s->v);
  return s != NULL;
}

static int song_put(const char *profile, const char *id, const double v[RS_PLAYERS_STATS]) {
  if (!plain(profile) || !is_id(id)) return 0;
  for (int i = 0; i < RS_PLAYERS_STATS; i++)
    if (!(v[i] >= 0) || !isfinite(v[i])) return 0;  // none is ever less than nothing
  struct song *s = song_of(profile, id);
  if (s && !memcmp(s->v, v, sizeof s->v)) return 1;
  if (!s) {
    if (g_songs == SONGS_MAX) memmove(g_song, g_song + 1, (size_t)--g_songs * sizeof *g_song);
    if (g_songs == g_songs_room) {
      const int room = g_songs_room ? 2 * g_songs_room : 32;
      struct song *more = realloc(g_song, (size_t)room * sizeof *more);
      if (!more) return 0;
      g_song = more, g_songs_room = room;
    }
    s = &g_song[g_songs++];
    snprintf(s->profile, sizeof s->profile, "%s", profile);
    snprintf(s->id, sizeof s->id, "%s", id);
  }
  memcpy(s->v, v, sizeof s->v);
  g_dirty = 1;
  return 1;
}

void rs_players_saved_set_song(const char *profile, const char *id, const double v[RS_PLAYERS_STATS]) {
  if (rs_players_more()) song_put(profile, id, v);
}

// A song's line: one that isn't that many numbers a song can have is passed over by itself
static void song_read(const char *profile, const char *id, const char *text) {
  double v[RS_PLAYERS_STATS];
  for (int i = 0; i < RS_PLAYERS_STATS; i++) {
    char *end;
    v[i] = strtod(text, &end);
    if (end == text || (*end && *end != ' ')) return;
    text = end;
  }
  if (!*text) song_put(profile, id, v);
}

// One line, its end cut off, into the choices or the section `profile`: 0 when it is none of ours
static int line_read(char *line, char *profile) {
  size_t n = strlen(line);
  if (!n || *line == '#') return 1;
  if (*line == '[') {
    if (line[n - 1] != ']') return 0;
    line[n - 1] = 0;
    if (!plain(line + 1)) return 0;
    snprintf(profile, NAME, "%s", line + 1);
    return 1;
  }
  char *value = strchr(line, '=');
  if (!value || value == line || !plain(line)) return 0;
  *value++ = 0;
  if (*profile && is_id(line)) return song_read(profile, line, value), 1;
  if (*profile) return put(profile, line, value);
  for (int i = 0; i < RS_PLAYERS_MORE; i++)
    for (int c = 0; c < CHOICES; c++) {
      char key[KEY];
      snprintf(key, sizeof key, "player%d.%s", RS_PLAYERS_GAME + i + 1, CHOICE[c]);
      if (strcmp(line, key)) continue;
      if (*value && !plain(value)) return 0;
      snprintf(g_choice[i][c], NAME, "%s", value);
      return 1;
    }
  return 0;
}

static void file_read(FILE *f) {
  static char line[2 * NAME], profile[NAME];
  int version = 0, good = 1;
  *profile = 0;
  while (good && fgets(line, sizeof line, f)) {
    size_t n = strcspn(line, "\n");
    if (!line[n] && !feof(f)) good = 0;  // longer than any of ours, or with a zero in it
    line[n] = 0;
    if (version) {
      good = good && line_read(line, profile);
    } else if (n && *line != '#') {
      char *end = line;
      if (!strncmp(line, "version=", 8)) version = (int)strtol(line + 8, &end, 10);
      if (version <= 0 || *end) good = 0;
      if (good && version > VERSION) {
        rs_mods_logf("players: " FILE_NAME " is a later version's (%d): not read, and left as it is", version);
        g_locked = 1;
        return;
      }
    }
  }
  if (good && version && !ferror(f)) return;
  rs_mods_logf("players: " FILE_NAME " can't be read as ours, and is passed over");
  memset(g_choice, 0, sizeof g_choice);
  g_n = g_songs = 0;
}

void rs_players_saved_start(void) {
  char path[1024];
  memset(g_choice, 0, sizeof g_choice);
  memset(g_moved, 0, sizeof g_moved);
  g_n = g_songs = g_dirty = g_locked = 0;
  if (!rs_players_more() || !path_of(path, sizeof path, "")) return;
  FILE *f = fopen(path, "r");
  if (!f) return;
  file_read(f);
  fclose(f);
  g_dirty = 0;  // (what was just read)
}

// The profile of a line to be written, the options' first and then the songs'
static const char *profile_at(int i) { return i < g_n ? g_kept[i].profile : g_song[i - g_n].profile; }

static void file_write(void) {
  static int said;
  char path[1024], part[1024];
  g_dirty = 0;
  if (g_locked || !path_of(path, sizeof path, "") || !path_of(part, sizeof part, ".part")) return;
  FILE *f = fopen(part, "w");
  if (f) {
    fprintf(f, "# What players 3 and 4 chose and played, written by RS Re-ARMed\nversion=%d\n", VERSION);
    for (int i = 0; i < RS_PLAYERS_MORE; i++)
      for (int c = 0; c < CHOICES; c++)
        if (*g_choice[i][c]) fprintf(f, "player%d.%s=%s\n", RS_PLAYERS_GAME + i + 1, CHOICE[c], g_choice[i][c]);
    for (int i = 0; i < g_n + g_songs; i++) {
      const char *profile = profile_at(i);
      int first = 1;
      for (int k = 0; k < i && first; k++) first = strcmp(profile_at(k), profile) != 0;
      if (!first) continue;
      fprintf(f, "\n[%s]\n", profile);
      for (int k = i; k < g_n; k++)
        if (!strcmp(g_kept[k].profile, profile)) fprintf(f, "%s=%s\n", g_kept[k].key, g_kept[k].value);
      for (int k = 0; k < g_songs; k++) {
        if (strcmp(g_song[k].profile, profile)) continue;
        fprintf(f, "%s=", g_song[k].id);
        for (int n = 0; n < RS_PLAYERS_STATS; n++) {  // short when that is the number
          const double v = g_song[k].v[n];
          char text[KEY];
          snprintf(text, sizeof text, "%.9g", v);
          if (strtod(text, NULL) != v) snprintf(text, sizeof text, "%.17g", v);
          fprintf(f, "%s%c", text, n + 1 < RS_PLAYERS_STATS ? ' ' : '\n');
        }
      }
    }
    const int bad = ferror(f);
    if (!fclose(f) && !bad && !rename(part, path)) return;
    unlink(part);
  }
  if (!said++) rs_mods_logf("players: " FILE_NAME " could not be written: what players 3 and 4 choose is not kept");
}

// --- who plays, and on what --------------------------------------------------------------------------------
static const char *choice(int player, int c) {
  const int i = player - RS_PLAYERS_GAME;
  return i >= 0 && i < RS_PLAYERS_MORE && *g_choice[i][c] ? g_choice[i][c] : NULL;
}
const char *rs_players_saved_profile(int player) { return choice(player, PROFILE); }
const char *rs_players_saved_input(int player) { return choice(player, INPUT); }

static void chosen(int player, int c, const char *name) {
  char *was = g_choice[player - RS_PLAYERS_GAME][c];
  if (!name || !plain(name)) name = "";
  if (!strcmp(was, name)) return;
  snprintf(was, NAME, "%s", name);
  g_dirty = 1;
}

static int ours(int player) { return player >= RS_PLAYERS_GAME && player < RS_PLAYERS_GAME + rs_players_more(); }

void rs_players_saved_chose_input(int player) {
  if (!ours(player)) return;
  const char *name = rs_players_input_name(player);
  char mic[NAME + sizeof RS_PLAYERS_MIC];
  snprintf(mic, sizeof mic, RS_PLAYERS_MIC "%s", name ? name : "");
  chosen(player, INPUT, name && rs_players_is_mic(player) ? mic : name);
}

void rs_players_saved_chose_profile(int player) {
  if (!ours(player)) return;
  chosen(player, PROFILE, rs_players_profile(player));
  if (rs_players_profile(player)) return;
  while (++player < RS_PLAYERS_GAME + rs_players_more()) chosen(player, PROFILE, NULL);  // out with the one before
}

// --- the volumes -------------------------------------------------------------------------------------------
void rs_players_saved_volume(const char *profile, const char *key, float *volume) {
  const char *value = get(profile, key);
  char *end = NULL;
  const float v = value ? strtof(value, &end) : -1;
  if (value && *value && !*end && v >= 0 && v <= FULL) *volume = v;
}

void rs_players_saved_set_volume(const char *profile, const char *key, float volume) {
  char value[KEY];
  snprintf(value, sizeof value, "%g", volume);
  put(profile, key, value);
}

// --- the options -------------------------------------------------------------------------------------------
// the scratch block, where the game can read it: a string of the game's or what a call answers, a key, a text
enum { STRING = 0, KEY_AT = RS_MODS_TEXT, TEXT_AT = KEY_AT + KEY, SIZE = TEXT_AT + KEY };
static uint8_t *g_mem;

static int can_options(void) {
  return RC_ADDR(profile_get_bool) && RC_ADDR(profile_get_float) && RC_ADDR(input_profile_string) &&
         RC_ADDR(profile_set_bool) && RC_ADDR(profile_set_u8) && RC_ADDR(profile_set_string) &&
         (g_mem || (g_mem = rc_guest_alloc(SIZE)));
}

static uint64_t key_text(const char *key) {
  snprintf((char *)g_mem + KEY_AT, KEY, "%s", key);
  return RC_GUEST(g_mem + KEY_AT);
}

static int option_can(const struct option *o, const char *value) {
  if (o->kind == TEXT) return !strcmp(value, o->can[0]) || !strcmp(value, o->can[1]);
  return value[0] >= '0' && value[0] <= '0' + o->most && !value[1];
}

// A player's option as a text, in value[KEY]; empty when it has none, or one the page can't give it
static void option_get(int player, const struct option *o, char *value) {
  const uint64_t key = key_text(o->key), out = RC_GUEST(g_mem + STRING);
  *value = 0;
  if (o->kind == TEXT) {
    rs_mods_text_begin(g_mem + STRING);
    OV_GUEST(input_profile_string, (uint64_t)player, key, out);
    rs_mods_text_end(g_mem + STRING, value, KEY);
  } else if (o->kind == SWITCH) {
    g_mem[STRING] = 0;
    if ((uint8_t)OV_GUEST(profile_get_bool, (uint64_t)player, key, out)) snprintf(value, KEY, "%d", g_mem[STRING] != 0);
  } else {
    float v = 0;
    memset(g_mem + STRING, 0, sizeof v);
    if ((uint8_t)OV_GUEST(profile_get_float, (uint64_t)player, key, out)) {
      memcpy(&v, g_mem + STRING, sizeof v);
      snprintf(value, KEY, "%g", v);
    }
  }
  if (!option_can(o, value)) *value = 0;
}

static void option_set(int player, const struct option *o, const char *value) {
  const uint64_t key = key_text(o->key);
  if (o->kind == SWITCH) {
    OV_GUEST(profile_set_bool, (uint64_t)player, key, (uint64_t)(*value == '1'));
  } else if (o->kind == NUMBER) {
    OV_GUEST(profile_set_u8, (uint64_t)player, key, (uint64_t)(*value - '0'));
  } else {
    char *text = (char *)g_mem + TEXT_AT;
    snprintf(text, KEY, "%s", value);
    rs_game_string_over((rs_game_string *)(void *)(g_mem + STRING), text, KEY);
    OV_GUEST(profile_set_string, (uint64_t)player, key, RC_GUEST(g_mem + STRING));
  }
}

// What is kept of one option of a profile's; null: nothing it can be
static const char *option_kept(const char *profile, int n) {
  const char *value = get(profile, OPTIONS[n].key);
  return value && option_can(&OPTIONS[n], value) ? value : NULL;
}

static void look(int player) {
  for (int n = 0; n < N; n++) option_get(player, &OPTIONS[n], g_seen[player - RS_PLAYERS_GAME][n]);
}

void rs_players_saved_options(int player) {
  const int i = player - RS_PLAYERS_GAME;
  const char *profile = rs_players_profile(player);
  if (!ours(player) || !profile || !can_options()) return;
  look(player);
  char line[300] = "";
  int path = 1, set = 0;
  for (int n = 0; n < PATH; n++) path = path && option_kept(profile, n);
  for (int n = path ? 0 : PATH; n < N; n++) {
    const char *value = option_kept(profile, n);
    if (!value || !strcmp(value, g_seen[i][n])) continue;
    option_set(player, &OPTIONS[n], value);
    const size_t at = strlen(line);
    snprintf(line + at, sizeof line - at, " %s %s", OPTIONS[n].key, value);
    set |= n < PATH;
  }
  if (set) {  // another path than the profile's: its first arrangement, as the page has it on a change
    OV_GUEST(profile_set_bool, (uint64_t)player, key_text("Representative"), 1);
    OV_GUEST(profile_set_bool, (uint64_t)player, key_text("BonusArr"), 0);
    OV_GUEST(profile_set_u8, (uint64_t)player, key_text("ArrangementSet"), 0);
  }
  if (*line) rs_mods_logf("player %d options, as last time:%s", player + 1, line);
  g_moved[i] = 0;
  look(player);
}

void rs_players_saved_moved(int player) {
  const int i = player - RS_PLAYERS_GAME;
  if (!ours(player) || g_moved[i] || !rs_players_profile(player) || !can_options()) return;
  look(player);  // as they are before the page writes: only what the row changes is kept
  g_moved[i] = 1;
}

static void keep_options(int player, const char *profile) {
  const int i = player - RS_PLAYERS_GAME;
  char was[N][KEY];
  memcpy(was, g_seen[i], sizeof was);
  look(player);
  int path = 0;
  for (int n = 0; n < N; n++) {
    if (!*g_seen[i][n] || !strcmp(was[n], g_seen[i][n])) continue;
    if (n < PATH) path = 1;
    else put(profile, OPTIONS[n].key, g_seen[i][n]);
  }
  for (int n = 0; n < PATH && path; n++)
    if (*g_seen[i][n]) put(profile, OPTIONS[n].key, g_seen[i][n]);
}

// --- the profiles written ----------------------------------------------------------------------------------
// A profile written (players.c, on the thread the game saved on) has what was kept here by it of the options and the
// volumes: they go at the next frame, which is where the rest of the file is changed
static char g_written[2][NAME];
static pthread_mutex_t g_written_lock = PTHREAD_MUTEX_INITIALIZER;

void rs_players_saved_written(const char *profile) {
  pthread_mutex_lock(&g_written_lock);
  for (int k = 0; k < 2; k++)
    if (!*g_written[k] || !strcmp(g_written[k], profile)) {
      snprintf(g_written[k], NAME, "%s", profile);
      break;
    }
  pthread_mutex_unlock(&g_written_lock);
}

static void drop_written(void) {
  char gone[2][NAME];
  pthread_mutex_lock(&g_written_lock);
  memcpy(gone, g_written, sizeof gone);
  memset(g_written, 0, sizeof g_written);
  pthread_mutex_unlock(&g_written_lock);
  for (int k = 0; k < 2 && *gone[k]; k++) {
    int n = 0;
    for (int i = 0; i < g_n; i++)
      if (strcmp(g_kept[i].profile, gone[k])) g_kept[n++] = g_kept[i];
    if (n != g_n) g_dirty = 1;
    g_n = n;
  }
}

void rs_players_saved_frame(void) {
  drop_written();
  for (int player = RS_PLAYERS_GAME; player < RS_PLAYERS_GAME + rs_players_more(); player++) {
    const char *profile = rs_players_profile(player);
    int *moved = &g_moved[player - RS_PLAYERS_GAME];
    if (!profile || !*moved || !can_options()) continue;
    *moved = 0;
    keep_options(player, profile);
  }
  if (g_dirty) file_write();
}
