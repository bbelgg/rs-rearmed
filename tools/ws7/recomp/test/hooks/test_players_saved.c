// What players 3 and 4 chose, kept from one run to the next (overrides/mods/players_saved.c), without a game: the
// profiles' options are a table here, and the players what this test says they are. A run writes the file, the next
// one reads it; and a file that is broken, a later version's or not there. The same for what they played: a song's
// statistics by the profile and the arrangement.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_mod.h"

#include "mods/mods_shared.h"
#include "mods/players.h"
#include "mods/players_song.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// --- the runtime, the game and players.c, as far as they are asked ------------------------------------------
const int rc_guest_ptr_size = 8;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
static char g_log[4096];
rs_mods_config rs_mods_cfg;
void rs_mods_logf(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  const size_t n = strlen(g_log);
  vsnprintf(g_log + n, sizeof g_log - n, fmt, ap);
  va_end(ap);
}
static int logged(const char *what) {  // and the log is empty after it
  const int has = *what ? strstr(g_log, what) != NULL : !*g_log;
  if (!has) printf("log: %s\n", g_log);
  *g_log = 0;
  return has;
}

uint64_t rc_addr(const char *name) { return *name ? 0x1000 : 0; }
void *rc_guest_alloc(size_t size) { return calloc(1, size); }

#define OPTIONS 16
static struct { char key[32], value[32]; } g_option[4][OPTIONS];
static char *option(uint64_t player, const char *key) {
  for (int i = 0; i < OPTIONS; i++) {
    if (!*g_option[player][i].key) snprintf(g_option[player][i].key, 32, "%s", key);
    if (!strcmp(g_option[player][i].key, key)) return g_option[player][i].value;
  }
  abort();
}

static int g_sets;
static char g_text[64];
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) {
  (void)n;
  char *v = option(a[0], RC_HOST(a[1]));
  void *out = RC_HOST(a[2]);
  if (!strcmp(name, "profile_get_bool")) return *v ? (*(uint8_t *)out = *v == '1', 1) : 0;
  if (!strcmp(name, "profile_get_float")) return *v ? (*(float *)out = strtof(v, NULL), 1) : 0;
  if (!strcmp(name, "input_profile_string")) return snprintf(g_text, sizeof g_text, "%s", v), *v != 0;
  g_sets++;
  if (!strcmp(name, "profile_set_string")) snprintf(v, 32, "%s", (char *)RC_HOST(((rs_game_string *)out)->text));
  else snprintf(v, 32, "%d", (int)a[2]);
  return 0;
}
void rs_mods_text_begin(uint8_t *s) { (void)s; *g_text = 0; }
void rs_mods_text_end(uint8_t *s, char *text, size_t room) { (void)s; snprintf(text, room, "%s", g_text); }

static int g_more = 2;
static const char *g_profile[4], *g_input[4];
int rs_players_more(void) { return g_more; }
const char *rs_players_profile(int player) { return g_profile[player]; }
const char *rs_players_input_name(int player) { return g_input[player]; }
static int g_mic[4];
int rs_players_is_mic(int player) { return g_mic[player]; }

// --- a run ---------------------------------------------------------------------------------------------------
static char g_path[1024], g_part[1024];

static void run(void) {  // a new one, in which nobody has a profile yet
  memset(g_option, 0, sizeof g_option);
  memset(g_profile, 0, sizeof g_profile);
  memset(g_input, 0, sizeof g_input);
  memset(g_mic, 0, sizeof g_mic);
  g_sets = 0;
  *g_log = 0;
  rs_players_saved_start();
}

static void profile_of(int player, const char *name) {  // read into the player's, as its owner has it
  g_profile[player] = name;
  strcpy(option(player, "GuitarClass"), "Standard");
  strcpy(option(player, "Route"), "0");
  strcpy(option(player, "GuitarSimulated"), "0");
  strcpy(option(player, "BonusArr"), "1");
  strcpy(option(player, "LeftHandGuitar"), "0");
  strcpy(option(player, "BassStyle"), "2+2");
  rs_players_saved_options(player);
}

static void file_is(const char *text) {
  FILE *f = fopen(g_path, "w");
  if (!f) exit(1);
  fputs(text, f);
  fclose(f);
}
static char *file(void) {
  static char text[1 << 17];
  FILE *f = fopen(g_path, "r");
  size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
  text[n] = 0;
  if (f) fclose(f);
  return text;
}
static int is(const char *a, const char *b) { return a && !strcmp(a, b); }

static void test_kept(void) {
  unlink(g_path);
  run();
  CHECK(!rs_players_saved_profile(2) && !rs_players_saved_input(3));
  profile_of(2, "A = [b] \xc3\xa4");
  profile_of(3, "Four");
  CHECK(!g_sets);
  rs_players_saved_frame();
  CHECK(access(g_path, F_OK));  // nobody chose anything

  g_input[2] = "Box channel 2";
  rs_players_saved_chose_input(2);
  rs_players_saved_chose_profile(2);
  rs_players_saved_chose_profile(3);
  rs_players_saved_chose_profile(1);  // the game's own: nothing
  rs_players_saved_set_volume(g_profile[2], "GuitarVolume", 35);
  strcpy(option(2, "BassStyle"), "4-IN-LINE");  // not the page's doing
  rs_players_saved_moved(2);                    // a row moves, and then the page writes: to a bass, by three keys
  strcpy(option(2, "GuitarClass"), "Bass");
  strcpy(option(2, "Route"), "2");
  rs_players_saved_moved(3);
  rs_players_saved_moved(1);
  rs_players_saved_frame();
  CHECK(access(g_part, F_OK));
  CHECK(is(file(), "# What players 3 and 4 chose and played, written by RS Re-ARMed\nversion=2\n"
                   "player3.profile=A = [b] \xc3\xa4\nplayer3.input=Box channel 2\nplayer4.profile=Four\n"
                   "\n[A = [b] \xc3\xa4]\nGuitarVolume=35\nGuitarClass=Bass\nRoute=2\nGuitarSimulated=0\n"));
  unlink(g_path);
  rs_players_saved_frame();
  CHECK(access(g_path, F_OK));  // nothing new, nothing written
  rs_players_saved_moved(3);
  strcpy(option(3, "LeftHandGuitar"), "1");
  rs_players_saved_frame();
  CHECK(strstr(file(), "\n[Four]\nLeftHandGuitar=1\n") != NULL);

  // the next run
  run();
  CHECK(is(rs_players_saved_profile(2), "A = [b] \xc3\xa4") && is(rs_players_saved_profile(3), "Four"));
  CHECK(is(rs_players_saved_input(2), "Box channel 2") && !rs_players_saved_input(3) && !rs_players_saved_input(1));
  CHECK(logged(""));
  profile_of(2, "A = [b] \xc3\xa4");
  CHECK(is(option(2, "GuitarClass"), "Bass") && is(option(2, "Route"), "2") && is(option(2, "BassStyle"), "2+2"));
  CHECK(is(option(2, "BonusArr"), "0") && is(option(2, "Representative"), "1"));  // the new path's first arrangement
  CHECK(logged("player 3 options, as last time: GuitarClass Bass Route 2"));
  profile_of(3, "Another");  // another profile has none of it
  CHECK(is(option(3, "LeftHandGuitar"), "0") && is(option(3, "BonusArr"), "1") && logged(""));
  float v = 80;
  rs_players_saved_volume("Four", "GuitarVolume", &v);
  CHECK(v == 80);
  rs_players_saved_volume("A = [b] \xc3\xa4", "GuitarVolume", &v);
  CHECK(v == 35);

  // Player 3 is out, and Player 4 with them
  g_profile[2] = g_profile[3] = NULL;
  rs_players_saved_chose_profile(2);
  rs_players_saved_frame();
  run();
  CHECK(!rs_players_saved_profile(2) && !rs_players_saved_profile(3) && rs_players_saved_input(2));

  // the same input as a microphone is another choice, kept as the switch names one; and back, and none
  g_input[2] = "Box channel 2";
  g_mic[2] = 1;
  rs_players_saved_chose_input(2);
  rs_players_saved_frame();
  run();
  CHECK(is(rs_players_saved_input(2), "mic:Box channel 2"));
  g_input[2] = "Box channel 2";
  rs_players_saved_chose_input(2);
  rs_players_saved_frame();
  run();
  CHECK(is(rs_players_saved_input(2), "Box channel 2"));
  g_mic[2] = 1;  // (with no input)
  rs_players_saved_chose_input(2);
  rs_players_saved_frame();
  run();
  CHECK(!rs_players_saved_input(2));
}

static void test_passed_over(void) {
  static const char *const BROKEN[] = {
      "", "junk", "player3.profile=X\n", "version=\n", "version=x\n", "version=0\n", "version=1x\n",
      "version=1\nplayer3.profile=X\nplayer5.profile=Y\n", "version=1\nplayer3.profile=X\nnothing\n",
      "version=1\nplayer3.profile=X\n[Y\n", "version=1\nplayer3.profile=X\n[]\n", "version=1\nplayer3.profile=X\n[Y]\n=1\n",
      "version=1\nplayer3.profile=X\n[Y]\nkey=a value that is far too long to be one of ours\n", "version=1\nplayer3.profile=a\tb\n",
  };
  for (size_t i = 0; i < sizeof BROKEN / sizeof *BROKEN; i++) {
    file_is(BROKEN[i]);
    run();
    CHECK(!rs_players_saved_profile(2) && logged("can't be read as ours"));
    rs_players_saved_frame();
    CHECK(is(file(), BROKEN[i]));  // until there is something to keep
  }
  static char deep[3000];  // a line longer than any of ours
  snprintf(deep, sizeof deep, "version=1\nplayer3.profile=%02500d\n", 1);
  file_is(deep);
  run();
  CHECK(!rs_players_saved_profile(2) && logged("can't be read as ours"));
  g_input[3] = "Box";
  rs_players_saved_chose_input(3);
  rs_players_saved_frame();
  CHECK(strstr(file(), "version=2\nplayer4.input=Box\n") != NULL);

  // a later version's: not read, and not written over
  file_is("# later\nversion=3\nplayer3.profile=X\n");
  run();
  CHECK(!rs_players_saved_profile(2) && logged("later version's (3)"));
  g_input[3] = "Box";
  rs_players_saved_chose_input(3);
  rs_players_saved_frame();
  rs_players_saved_set_song("X", "00112233445566778899AABBCCDDEEFF", (double[RS_PLAYERS_STATS]){0.5});
  rs_players_saved_frame();
  CHECK(is(file(), "# later\nversion=3\nplayer3.profile=X\n"));

  // ours, with values the page can't give: each is passed over
  file_is("version=1\n[X]\nGuitarClass=Flute\nRoute=1\nGuitarSimulated=0\nLeftHandGuitar=7\nBassStyle=4-IN-LINE\n"
          "GuitarVolume=900\nBassVolume=nan\n");
  run();
  profile_of(2, "X");
  CHECK(g_sets == 1 && is(option(2, "Route"), "0") && is(option(2, "BassStyle"), "4-IN-LINE"));
  float v = 80;
  rs_players_saved_volume("X", "GuitarVolume", &v);
  rs_players_saved_volume("X", "BassVolume", &v);
  CHECK(v == 80);
}

// What a profile played as player 3 or 4: the statistics of an arrangement
#define SONG_A "00112233445566778899AABBCCDDEEFF"
#define SONG_B "FFEEDDCCBBAA99887766554433221100"
static int song_is(const char *profile, const char *id, const double *want) {
  double v[RS_PLAYERS_STATS] = {-1, -1, -1, -1, -1, -1};
  return want ? rs_players_saved_song(profile, id, v) && !memcmp(v, want, sizeof v)
              : !rs_players_saved_song(profile, id, v) && v[0] == -1;
}

static void test_songs(void) {
  static const double A[RS_PLAYERS_STATS] = {0.75, 0.5, 0.75, 0.25, 0, 3}, B[RS_PLAYERS_STATS] = {1.0f / 3, 0, 1.0f / 3, 0, 1, 1},
                      A2[RS_PLAYERS_STATS] = {0.875, 0.75, 0.875, 0.75, 0, 4};
  unlink(g_path);
  run();
  CHECK(song_is("One", SONG_A, NULL));
  rs_players_saved_set_song("One", SONG_A, A);
  rs_players_saved_set_song("One", SONG_B, B);
  rs_players_saved_set_song("Two [2]", SONG_A, B);
  CHECK(song_is("One", SONG_A, A) && song_is("Two [2]", SONG_A, B) && song_is("Two [2]", SONG_B, NULL));
  rs_players_saved_set_volume("One", "GuitarVolume", 35);
  g_input[2] = "Box";
  rs_players_saved_chose_input(2);
  rs_players_saved_frame();
  CHECK(is(file(), "# What players 3 and 4 chose and played, written by RS Re-ARMed\nversion=2\nplayer3.input=Box\n"
                   "\n[One]\nGuitarVolume=35\n" SONG_A "=0.75 0.5 0.75 0.25 0 3\n" SONG_B "=0.3333333432674408 0 0.3333333432674408 0 1 1\n"
                   "\n[Two [2]]\n" SONG_A "=0.3333333432674408 0 0.3333333432674408 0 1 1\n"));
  unlink(g_path);
  rs_players_saved_set_song("One", SONG_A, A);  // as it is
  rs_players_saved_frame();
  CHECK(access(g_path, F_OK));
  // what can't be a song's is not kept: no profile, no identity, a number that is none
  rs_players_saved_set_song("", SONG_A, A);
  rs_players_saved_set_song("One", "00112233445566778899aabbccddeeff", A);
  rs_players_saved_set_song("One", SONG_A "0", A);
  rs_players_saved_set_song("One", SONG_B, (double[RS_PLAYERS_STATS]){0.5, 0.0 / 0.0});
  rs_players_saved_set_song("One", SONG_B, (double[RS_PLAYERS_STATS]){0.5, -0.25});
  rs_players_saved_set_song("One", SONG_B, (double[RS_PLAYERS_STATS]){0.5, 1.0 / 0.0});
  rs_players_saved_frame();
  CHECK(access(g_path, F_OK) && song_is("One", SONG_B, B));
  rs_players_saved_set_song("One", SONG_A, A2);
  rs_players_saved_frame();
  CHECK(strstr(file(), "\n[One]\nGuitarVolume=35\n" SONG_A "=0.875 0.75 0.875 0.75 0 4\n") != NULL);

  // the next run
  run();
  CHECK(song_is("One", SONG_A, A2) && song_is("One", SONG_B, B) && song_is("Two [2]", SONG_A, B) && logged(""));
  CHECK(is(rs_players_saved_input(2), "Box"));
  float v = 80;
  rs_players_saved_volume("One", "GuitarVolume", &v);
  CHECK(v == 35);
  rs_players_saved_frame();
  unlink(g_path);
  rs_players_saved_frame();
  CHECK(access(g_path, F_OK));  // read, and nothing new

  // a line of a song with numbers that are none of one is passed over by itself; a version 1 file is read
  file_is("version=1\nplayer3.profile=One\n[One]\n" SONG_A "=0.5 0.5 0.5 0.5 0 1\n" SONG_B "=0.5 0.5 0.5\n"
          "0123456789ABCDEF0123456789ABCDEF=0.5 0.5 0.5 0.5 0 1 7\n1123456789ABCDEF0123456789ABCDEF=0.5 -1 0.5 0.5 0 1\n"
          "2123456789ABCDEF0123456789ABCDEF=0.5 x 0.5 0.5 0 1\n3123456789ABCDEF0123456789ABCDEF=\n"
          "4123456789ABCDEF0123456789ABCDEF=nan 0 0 0 0 0\n5123456789ABCDEF0123456789ABCDEF=inf 0 0 0 0 0\n"
          "LeftHandGuitar=1\n[Two]\n" SONG_B "=0 0 0 0 0 2\n");
  run();
  CHECK(logged("") && is(rs_players_saved_profile(2), "One"));
  CHECK(song_is("One", SONG_A, (double[RS_PLAYERS_STATS]){0.5, 0.5, 0.5, 0.5, 0, 1}) && song_is("One", SONG_B, NULL));
  for (char c = '0'; c <= '5'; c++) {
    char id[] = "0123456789ABCDEF0123456789ABCDEF";
    id[0] = c;
    CHECK(song_is("One", id, NULL));
  }
  CHECK(song_is("Two", SONG_B, (double[RS_PLAYERS_STATS]){0, 0, 0, 0, 0, 2}));
  profile_of(2, "One");
  CHECK(is(option(2, "LeftHandGuitar"), "1"));
  *g_log = 0;
  // a song's line outside a profile's part is none of ours
  file_is("version=2\n" SONG_A "=0.5 0.5 0.5 0.5 0 1\n");
  run();
  CHECK(logged("can't be read as ours"));

  // more than the file holds: the one kept longest goes
  unlink(g_path);
  run();
  char id[33];
  for (int i = 0; i <= 1024; i++) {
    snprintf(id, sizeof id, "%032X", i);
    rs_players_saved_set_song(i & 1 ? "Odd" : "Even", id, A);
  }
  snprintf(id, sizeof id, "%032X", 0);
  CHECK(song_is("Even", id, NULL));
  snprintf(id, sizeof id, "%032X", 1);
  CHECK(song_is("Odd", id, A));
  rs_players_saved_frame();
  run();
  CHECK(song_is("Odd", id, A) && logged(""));
  snprintf(id, sizeof id, "%032X", 1024);
  CHECK(song_is("Even", id, A));
}

static void test_nothing(void) {
  // without the switch the file is neither read nor written
  file_is("version=1\nplayer3.profile=X\n");
  g_more = 0;
  run();
  CHECK(!rs_players_saved_profile(2) && logged(""));
  g_profile[2] = "Y";
  rs_players_saved_set_song("Y", SONG_A, (double[RS_PLAYERS_STATS]){0.5});
  rs_players_saved_chose_profile(2);
  rs_players_saved_options(2);
  rs_players_saved_moved(2);
  rs_players_saved_frame();
  CHECK(is(file(), "version=1\nplayer3.profile=X\n") && !g_sets);
  g_more = 1;  // three play: the fourth's is nobody's
  run();
  CHECK(is(rs_players_saved_profile(2), "X"));
  g_profile[3] = "Y";
  rs_players_saved_chose_profile(3);
  rs_players_saved_frame();
  CHECK(is(file(), "version=1\nplayer3.profile=X\n"));
  g_more = 2;

  // no home, and one that can't be written: a line, once
  unsetenv("RS_NATIVE_HOME");
  run();
  CHECK(!rs_players_saved_profile(2) && logged(""));
  setenv("RS_NATIVE_HOME", "/nowhere/at/all", 1);
  run();
  g_input[2] = "Box";
  rs_players_saved_chose_input(2);
  rs_players_saved_frame();
  CHECK(logged("could not be written"));
  g_input[2] = "Other";
  rs_players_saved_chose_input(2);
  rs_players_saved_frame();
  CHECK(logged(""));
}

// A profile written (players.c) takes what was kept by it of the options and volumes; its songs, which no profile
// of the game's keeps for players 3 and 4, and the choices stay. A version 2 file of an earlier run, with them all,
// is read as before, and they go once it is written.
static void test_written(void) {
  static const double A[RS_PLAYERS_STATS] = {0.75, 0.5, 0.75, 0.25, 0, 3};
  file_is("version=2\nplayer3.profile=One\nplayer4.profile=Two\n"
          "[One]\nGuitarVolume=35\nLeftHandGuitar=1\n" SONG_A "=0.75 0.5 0.75 0.25 0 3\n[Two]\nBassVolume=20\n");
  run();
  CHECK(is(rs_players_saved_profile(2), "One") && song_is("One", SONG_A, A) && logged(""));
  profile_of(2, "One");
  CHECK(is(option(2, "LeftHandGuitar"), "1") && logged("player 3 options, as last time: LeftHandGuitar 1"));
  float v = 80;
  rs_players_saved_volume("One", "GuitarVolume", &v);
  CHECK(v == 35);
  rs_players_saved_frame();
  unlink(g_path);
  rs_players_saved_written("One");  // (from the thread the game saved on: it goes at the next frame)
  CHECK(access(g_path, F_OK));
  rs_players_saved_frame();
  CHECK(is(file(), "# What players 3 and 4 chose and played, written by RS Re-ARMed\nversion=2\n"
                   "player3.profile=One\nplayer4.profile=Two\n"
                   "\n[Two]\nBassVolume=20\n\n[One]\n" SONG_A "=0.75 0.5 0.75 0.25 0 3\n"));
  v = 80;
  rs_players_saved_volume("One", "GuitarVolume", &v);
  CHECK(v == 80 && song_is("One", SONG_A, A));
  rs_players_saved_written("Nobody");  // nothing of it: nothing changes
  rs_players_saved_frame();
  CHECK(strstr(file(), "\n[Two]\nBassVolume=20\n") != NULL);
  run();  // the next run reads what is left
  CHECK(is(rs_players_saved_profile(3), "Two") && song_is("One", SONG_A, A) && logged(""));
  v = 80;
  rs_players_saved_volume("Two", "BassVolume", &v);
  CHECK(v == 20);
}

int main(int argc, char **argv) {
  char home[900];
  snprintf(home, sizeof home, "%s/players_saved", argc > 1 ? argv[1] : ".");
  mkdir(home, 0755);
  setenv("RS_NATIVE_HOME", home, 1);
  snprintf(g_path, sizeof g_path, "%s/players.txt", home);
  snprintf(g_part, sizeof g_part, "%s/players.txt.part", home);
  test_kept();
  test_passed_over();
  test_songs();
  test_written();
  test_nothing();
  printf("test_players_saved: %s\n", g_fail ? "FAILED" : "ok");
  return g_fail != 0;
}
