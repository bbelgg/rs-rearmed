// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h) in the menus: the Multiplayer options. Written as a
// mod is (rc_mod.h), one source for every edition; it does something only where the switch is taken, which is the
// Mac game so far. With the switch at 2 no mid point is hooked and nothing here runs.
//
// What the game has for two. The screen (the stage MP_Options) is a list of rows from its definition, five a
// player: NameP1, InstrumentP1, HandP1, HeadStockP1, StringsP1 and the same with P2, then two buttons. Its movie
// draws a panel for each name row and does not scroll: two players fill the screen. The class builds the screen by
// calling one function a player (mp_options_player_rows, with 0 and with 1), which finds the rows named for the
// player's number plus one, returns at once when there are none, and fills them from the player's profile; each
// row then carries its player's number, and a change of a row goes to that player's profile by it.
//
// What is added: a page for the next players. The overlay made with the switch (cache_overlay.py's
// edit_players_options) gives the game's manifest two more stages of the same class and movie, MP_Options3 with
// the rows of P3 and MP_Options34 with those of P3 and P4, back from which is MP_Options; and a mark, "Players", in
// the action of MP_Options' CONTINUE. Here, where the class is about to fill the two players' rows:
//   - on a page that has rows of P3 the function is called for players 2 and 3 as well (as many as the switch
//     asks for), and on a page without the row PROFILE below the name row's label gets the name of the saved
//     profile read for the player (players.c);
//   - on the first page CONTINUE's action goes to the page of this run's count, where the overlay left its mark.
//
// A row of our own, for every player on every page: OVERRIDE TO MAX, the "DDOverrideMax" of the profile's Options,
// which the game has in a song's pause menu alone. The overlay adds the row, MaxP<n>, a slider of NO and YES as
// INVERT STRINGS is; the game shows it and moves it as any slider of the page, and knows nothing more of it. So
// where the rows are filled its slider is set from the player's profile, with the game's own calls; and where the
// page hears of a slider that changed (the mid point players_options_row) one named MaxP<n> is written to that
// player's profile. Players 1 and 2's is then saved with their profile by CONTINUE, as the rest of the page.
//
// And one for players 3 and 4 on their page: PROFILE, ProfileP<n>, a slider whose places are "-" and the saved
// profiles in the game's order, worded here as the page words a row's value. One chosen is read into the player's
// as RS_MODS_PLAYER3_PROFILE's is (players.c: read, and written back when it has changed), and the player's rows are filled again from
// it, as the page's build fills them. The movie keeps the reach a slider was made with, so the row has places for
// PROFILES of them, and a move past the last profile is put back. The row is also who plays: "-" is a player that
// is out, so two, three or four play by the profiles chosen (rs_players_playing), up to the switch's count.
//
// And INPUT, InputP<n>, made the same way: "Disconnected" and the inputs the game has, by their names. The one
// chosen is the player's from then on (players.c gives it a slot, a detector and the player's sound, as it does
// RS_MODS_PLAYER3_INPUT's); one that another player has is passed over, on to the next free one. After them each
// input but a Real Tone Cable is there once more, as a microphone: "Mic: <name>". Which it is makes the mode in the
// player's profile in memory, by which the game listens and sets the gain.
//
// Players 1 and 2 have INPUT on the game's page too, and theirs is their profile's, as the game's own Options
// writes it: Real Tone Cable, Disconnected, each of the game's inputs as the profile's Direct Connect input, and each
// once more as its microphone, "Mic: <name>". One another player has is passed over, a cable too when no other is
// free. A choice is written to the profile (the mode, and the input's name) and put to work with the game's own calls,
// which bind every input again; CONTINUE then saves it with the profile. The row says what the player plays on: where
// another player has the input a profile names, the game has given its player the first free one.
//
// PROFILE is there for Player 2 too, who signs in with it (players_signin.c: the game's own sign-in, loading and
// saving), so the screen that asks for Player 2's profile before this page is passed by, but where the row has
// none for them (second_way). The game says "loading" in a dialog for each sign-in, so the profile is the slider's
// once the slider has rested, or the focus has left it. Until it is signed in the page tells the profile of no
// change. The main menu signs Player 2 out, so the first place, "-", is where the row begins: the page of the next
// visit takes up the profile of the last one, and CONTINUE does nothing while there is none.
//
// SWAP CABLE ASSIGNMENT trades the slots of players 1 and 2's guitars. The game offers it when both are in one mode,
// whatever that is; with INPUT on the page it is for two Real Tone Cables, and off otherwise. The game asks one
// function wherever it matters (the button, the footer's Swap Cables, and the swap itself); Learn & Play has it in
// place there, at four mid points.
//
// The two meters at the right are players 1 and 2's on the game's page. On the next one they are players 3 and 4's:
// each frame the page asks for the level of two inputs, by their ids, and those are the players' there (the two mid
// points mp_options_meter). The graph beside each is drawn by one object all the pages' meters share, which the
// meters of a page that closes turn off, after those of the page that follows are made: so the page that is
// shown turns it on. The level itself is the input's note detector's, which hears nothing until it is started. The
// game has those of its two inputs listen in the menus; a player's of ours is started here when the page is shown,
// and stopped when the page has gone, as a song or its tuner starts them for itself.
//
// With more than two in, the Multiplayer menu (MP_Main) has Play a Song and Nonstop Play. The other three are for two,
// and the game has a way of its own to lock them: a missing session mode, and one for both Head-to-Head and Duet.
// It asks where it builds the menu and at each step up or down, and there (the mid points mp_main) the answers are
// made "locked". One that gets the focus all the same, by the mouse say, does nothing when it is chosen.
// Its way back is MP_Options by its definition; here it is the last page of the options that was shown, the next
// players' when one went through it.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"

#define NAME RS_PLAYERS_NAME

#define MAX_ROW "Max"            // our row of a player: MaxP<n>
#define MAX_KEY "DDOverrideMax"  // the switch of the profile's Options it shows
#define PROFILE_ROW "Profile"    // the row of a player of ours: ProfileP<n>
#define PROFILES 16  // saved profiles it offers, at most: the row's reach in the overlay (PLAYERS_PROFILES)
#define INPUT_ROW "Input"
#define INPUTS 10
#define CHOICES (2 * INPUTS)  // each is there again after them, as a microphone
#define INPUT_P2 2    // the game's input of Player 2's guitar (Player 1's is 0)
#define GAME_MODES 2  // a player of the game's has these places before the inputs: the modes without one by name

// the scratch block, in the game's memory
enum { OUT = 0, KEY = 8, KEYTEXT = 24, TEXT = 56, PATH = 56 + 256 + 16, STRING = PATH + 32, SIZE = STRING + RS_MODS_TEXT };
static uint8_t *g_mem;
static int g_page_value = -1, g_row_page = -1, g_row_slider = -1, g_rows, g_profiles, g_signed;

static int mem(void) { return g_mem || (g_mem = rc_guest_alloc(SIZE)); }

// An object's member, borrowed, or 0
static uint64_t find(uint64_t object, const char *name) {
  if (!object) return 0;
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", name);
  return OV_GUEST(json_find, object, (uint64_t)(uintptr_t)(g_mem + KEYTEXT));
}

static void set_text(uint64_t object, const char *name, const char *text) {
  uint8_t *out = g_mem + OUT, *key = g_mem + KEY;
  memset(g_mem, 0, KEYTEXT);
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", name);
  snprintf((char *)g_mem + TEXT, SIZE - TEXT, "%s", text);
  rs_g_key(key, (const char *)g_mem + KEYTEXT);
  OV_GUEST(json_set_text, (uint64_t)(uintptr_t)out, object, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(g_mem + TEXT));
  uint64_t set = rs_g_ptr(out);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  rs_g_key_free(key);
}

static void set_bool(uint64_t object, const char *name, int on) {
  uint8_t *out = g_mem + OUT, *key = g_mem + KEY;
  memset(g_mem, 0, KEYTEXT);
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", name);
  rs_g_key(key, (const char *)g_mem + KEYTEXT);
  OV_GUEST(json_set_bool, (uint64_t)(uintptr_t)out, object, (uint64_t)(uintptr_t)key, (uint64_t)on);
  uint64_t set = rs_g_ptr(out);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  rs_g_key_free(key);
}

// One of the game's strings for a call to read, in the scratch block, with the text (cut to its room) outside it
static uint64_t string(const char *text) {
  char *copy = (char *)g_mem + TEXT;
  uint8_t *s = g_mem + PATH;
  int n = snprintf(copy, PATH - TEXT, "%s", text);
  if (n >= PATH - TEXT) n = PATH - TEXT - 1;
  rs_g_string_over(s, copy, (size_t)n + 1);
  return RC_GUEST(s);
}

// The text beside a slider. Learn & Play takes the string itself as the argument, six words, and destroys it: its
// text is then a block of the game's
static void slider_text(uint64_t s, const char *text) {
  if (RS_G64()) {
    OV_GUEST(ui_slider_text, s, string(text));
    return;
  }
  enum { HINT = 0x400 };  // how the game asks for a string's block
  const size_t room = strlen(text) + 1;
  const uint64_t block = OV_GUEST(efd_malloc, room, HINT);
  if (!block) return;
  memcpy(RC_HOST(block), text, room);
  OV_GUEST(ui_slider_text, s, block, 0, 0, 0, block + room - 1, block + room);
}

// An input's name as the page has room for it beside the slider, where the meters begin: about `wide` characters. A
// longer one loses the middle, so that the channel stays: "Focusrite... ch 2". `out` is NAME bytes.
#define WIDE 18
static const char *shown(const char *name, int wide, char *out) {
  const char *channel = strstr(name, " channel ");
  char tail[16] = "...";
  int chars = 0;
  for (const char *c = name; *c; c++) chars += (*c & 0xc0) != 0x80;  // (UTF-8: not the bytes that go on with one)
  if (chars <= wide) return name;
  const char *number = strrchr(name, ' ');  // the number of one of two inputs of a name (players.c), "<name> 2"
  if (channel && strlen(channel) < sizeof tail) snprintf(tail, sizeof tail, "... ch %.4s", channel + strlen(" channel "));
  else if (number && number[1] && strspn(number + 1, "0123456789") == strlen(number + 1) && strlen(number) <= 3)
    snprintf(tail, sizeof tail, "...%s", number);
  int left = wide - (int)strlen(tail), n = 0;
  for (; name[n]; n++)
    if ((name[n] & 0xc0) != 0x80 && left-- == 0) break;
  while (n > 0 && name[n - 1] == ' ') n--;
  snprintf(out, NAME, "%.*s%s", n, name, tail);
  return out;
}

// The slider of a player's row on the page, or 0: the page's control at "Buttons.<row>P<n>.States", as the game
// looks its own up
static uint64_t slider(const uint8_t *page, const char *row, int player) {
  char path[48];
  snprintf(path, sizeof path, "Buttons.%sP%d.States", row, player + 1);
  return OV_GUEST(ui_find, RC_GUEST(page), string(path));
}

static void slide(uint64_t s, float value) {  // a slider set as the game sets a row of its own
  uint32_t bits;
  memcpy(&bits, &value, 4);
  const uint64_t args[] = {bits, s, 0};
  rc_call_name_f("ui_slider_set", args, 3, 1u << 0);
  OV_GUEST(ui_slider_refresh, s);
}

// A player's OVERRIDE TO MAX on the page, where it has the row: the profile's, set as the game sets a row of its own
static void fill_max(const uint8_t *page, int player) {
  uint64_t s = g_rows ? slider(page, MAX_ROW, player) : 0;
  if (!s) return;
  g_mem[OUT] = 0;
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", MAX_KEY);
  OV_GUEST(profile_get_bool, (uint64_t)player, RC_GUEST(g_mem + KEYTEXT), RC_GUEST(g_mem + OUT));
  slide(s, g_mem[OUT] ? 1.0f : 0.0f);
}

// The place of the player's profile among the saved ones' `names`, from 1; 0 with none read
static int profile_place(int player, char (*names)[NAME], int n) {
  const char *now = rs_players_profile(player);
  for (int k = 0; now && k < n; k++)
    if (!strcmp(names[k], now)) return k + 1;
  return 0;
}

// A player's PROFILE on the page, where it has the row: 1 when it has
static int fill_profile(const uint8_t *page, int player) {
  uint64_t s = g_profiles ? slider(page, PROFILE_ROW, player) : 0;
  if (!s) return 0;
  static char names[PROFILES][NAME];
  int n = rs_players_saved(names, PROFILES);
  if (n < 0) n = 0;
  slide(s, (float)profile_place(player, names, n));
  return 1;
}

// What a player of ours chooses from on INPUT, into `names`: the game's inputs (as many as `direct` gets), then those
// that can be a microphone again, as one: how many in all
static int input_choices(char (*names)[NAME], int *direct) {
  int n = rs_players_inputs(names, INPUTS);
  if (n < 0) n = 0;
  *direct = n;
  for (int k = 0; k < *direct; k++)
    if (rs_players_can_mic(names[k])) memcpy(names[n++], names[k], NAME);
  return n;
}

// The place of the player's own among them, from 1; 0 with none
static int input_place(int player, char (*names)[NAME], int direct, int n) {
  const char *now = rs_players_input_name(player);
  const int mic = rs_players_is_mic(player);
  for (int k = mic ? direct : 0; now && k < (mic ? n : direct); k++)
    if (!strcmp(names[k], now)) return k + 1;
  return 0;
}

static void fill_input(const uint8_t *page, int player) {
  uint64_t s = g_profiles ? slider(page, INPUT_ROW, player) : 0;
  if (!s) return;
  static char names[CHOICES][NAME];
  if (rs_players_input_taken(player)) {  // (Player 2's profile has it, say: none, rather than one that isn't heard)
    rs_mods_logf("player %d input: \"%s\" is another player's now", player + 1, rs_players_input_name(player));
    rs_players_set_input(player, NULL, 0);
  }
  int direct, n = input_choices(names, &direct);
  slide(s, (float)input_place(player, names, direct, n));
}

// The detectors the page has listening, by the meter's place
#define GONE_FRAMES 30  // without the page for so many, it has gone
static uint8_t g_listens[RS_PLAYERS_MORE];
static int g_unseen;

static void listen(int k) {  // each frame of the page: an input that came, or came back, is started
  uint64_t input = (uint64_t)rs_players_input(RS_PLAYERS_GAME + k);
  if (!RC_ADDR(detect_start) || !RC_ADDR(detect_stop)) return;
  g_unseen = 0;
  if (!rs_players_hears(RS_PLAYERS_GAME + k)) {
    g_listens[k] = 0;
  } else if (!g_listens[k]) {
    OV_GUEST(detect_start, input);
    g_listens[k] = 1;
    rs_mods_logf("player %d meter: listening", RS_PLAYERS_GAME + k + 1);
  }
}

static void listen_end(int k) {
  if (!g_listens[k]) return;
  g_listens[k] = 0;
  OV_GUEST(detect_stop, (uint64_t)rs_players_input(RS_PLAYERS_GAME + k));
}

void rs_players_menu_frame(void) {
  if ((g_listens[0] || g_listens[1]) && ++g_unseen >= GONE_FRAMES) {
    for (int k = 0; k < RS_PLAYERS_MORE; k++) listen_end(k);
    rs_players_inputs_out();
  }
}

// A player's INPUT moved to a place: the player takes the input there, or the next one on that no other player
// has; with none on that way the slider is put back. The first place is no input. And the place is worded, a
// microphone as "Mic: <name>".
static void on_input(uint64_t s, int player) {
  static char names[CHOICES][NAME];
  static int busy;  // (setting the slider comes here again)
  if (!busy) {
    int direct, n = input_choices(names, &direct);
    int to = (int)lrintf(RC_LD(float, (const uint8_t *)RC_HOST(s) + RC_OFF(ui_slider_value))), at = input_place(player, names, direct, n);
    int want = to > n ? n : to < 0 ? 0 : to;
    busy = 1;
    if (want != at) {
      listen_end(player - RS_PLAYERS_GAME);  // (while it still has the input: the page starts it on the next one)
      const int step = want > at ? 1 : -1;
      while (want >= 1 && want <= n && !rs_players_set_input(player, names[want - 1], want > direct)) want += step;
      if (want < 1) {
        want = 0;
        rs_players_set_input(player, NULL, 0);
      } else if (want > n) {
        want = at;
        rs_players_set_input(player, at ? names[at - 1] : NULL, at > direct);
      }
      rs_players_saved_chose_input(player);
    }
    if (want != to) slide(s, (float)want);
    busy = 0;
  }
  const char *now = rs_players_input_name(player);
  char text[NAME], mic[NAME + 8];
  const int is_mic = rs_players_is_mic(player);
  if (now) snprintf(mic, sizeof mic, "%s%s", is_mic ? "Mic: " : "", shown(now, is_mic ? WIDE - 5 : WIDE, text));
  slider_text(s, now ? mic : "Disconnected");
}

// The game's own rows of a player, in the page's order, kept from telling the page of their change, and let again
static const char *const GAME_ROWS[] = {
    "Instrument", "Hand", "HeadStock", "Strings",
};
enum { GAME_ROWS_N = sizeof GAME_ROWS / sizeof *GAME_ROWS };
typedef struct { uint64_t s[GAME_ROWS_N], told[GAME_ROWS_N]; } quiet_rows;

static void rows_quiet(const uint8_t *page, int player, quiet_rows *q) {
  const uint64_t none = 0;
  for (int k = 0; k < GAME_ROWS_N; k++) {
    if (!(q->s[k] = slider(page, GAME_ROWS[k], player))) continue;
    q->told[k] = rs_g_ptr((const uint8_t *)RC_HOST(q->s[k]) + RC_OFF(ui_slider_changed));
    memcpy((uint8_t *)RC_HOST(q->s[k]) + RC_OFF(ui_slider_changed), &none, (size_t)rc_guest_ptr_size);
  }
}

static void row_tells(quiet_rows *q, int k) {
  if (q->s[k]) memcpy((uint8_t *)RC_HOST(q->s[k]) + RC_OFF(ui_slider_changed), &q->told[k], (size_t)rc_guest_ptr_size);
  q->s[k] = 0;
}

// A player's rows filled again as the page's build fills them: the game's function, with no slider telling the page
// of its change. With `tell`, from a profile just read, the page is then told of each in turn. (Told as they are set,
// the page takes a path set as the player's change of path, and gives the profile that path's first headstock
// before the headstock's row is read from it.)
static void fill_again(const uint8_t *page, int player, int tell) {
  quiet_rows q;
  rows_quiet(page, player, &q);
  OV_GUEST(mp_options_player_rows, RC_GUEST(page), (uint64_t)player);
  for (int k = 0; k < GAME_ROWS_N; k++) {
    if (tell && q.s[k]) OV_GUEST(mp_options_row_changed, RC_GUEST(page), q.s[k]);
    row_tells(&q, k);
  }
}

// INPUT of a player of the game's: Real Tone Cable, Disconnected, the game's inputs as Direct Connect, and each again
// as a microphone, which is what players 3 and 4 choose from too (theirs has the cables by name).
static int g_game_inputs, g_game_busy, g_game_shown[RS_PLAYERS_GAME] = {-1, -1};

static const void *key(uint64_t word) { return rc_mod_ptr((const void *)(uintptr_t)word); }

// The modes of the places before the inputs
static const uint8_t GAME_MODE[GAME_MODES] = {RS_MODS_MODE_CABLE, RS_MODS_MODE_DISCONNECTED};
static const char *const GAME_MODE_WORD[GAME_MODES] = {"Real Tone Cable", "Disconnected"};

// What a player of the game's chooses from after those, into `names`: the inputs but the Real Tone Cables, whose mode
// is their own (as many as `direct` gets), then the same as microphones: how many in all
static int game_choices(char (*names)[NAME], int *direct) {
  int n = rs_players_inputs(names, INPUTS), m = 0;
  for (int k = 0; k < n; k++)
    if (!rs_players_is_cable(names[k])) memmove(names[m++], names[k], NAME);
  *direct = m;
  for (int k = 0; k < *direct; k++)
    if (rs_players_can_mic(names[k])) memcpy(names[m++], names[k], NAME);
  return m;
}

// The input the profile names for its mode, Direct Connect or the microphone: which of the choices it is, -1 for one
// that isn't there and with any other mode. `saved` gets the name, the device's.
static int game_named(int player, uint8_t mode, char (*names)[NAME], int direct, int n, char *saved) {
  const int mic = mode == RS_MODS_MODE_MIC;
  const void *k = mic ? key(RC_GA(input_key_mic)) : mode == RS_MODS_MODE_DIRECT ? key(RC_GA(input_key_direct)) : NULL;
  saved[0] = 0;
  if (!k) return -1;
  rs_mods_text_begin(g_mem + STRING);
  OV_GUEST(input_profile_string, (uint64_t)player, (uint64_t)(uintptr_t)k, RC_GUEST(g_mem + STRING));
  rs_mods_text_end(g_mem + STRING, saved, NAME);
  const int from = mic ? direct : 0, to = mic ? n : direct;
  char has[NAME], device[NAME];
  int first = -1;
  if (!rs_players_game_has(player, has)) has[0] = 0;
  for (int i = from; i < to; i++) {
    if (strcmp(names[i], saved) && strcmp(rs_players_input_device(names[i], device), saved)) continue;
    if (!strcmp(names[i], has)) return i;  // of two of a name, the one the player has
    if (first < 0) first = i;              // or else the first, as the game finds it
  }
  return first;
}

// The place of a player's input. An input the profile names that isn't there, or is another player's, is not what they
// play on: the game has then given them the first that was free, and that one's place it is. -1 with none, and for a
// profile with no mode; `saved` then has the name of an input that isn't there.
static int game_place(int player, char (*names)[NAME], int direct, int n, char *saved) {
  const uint8_t mode = (uint8_t)OV_GUEST(input_mode, (uint64_t)player);
  for (int k = 0; k < GAME_MODES; k++)
    if (mode == GAME_MODE[k]) return saved[0] = 0, k;
  const int named = game_named(player, mode, names, direct, n, saved);
  if (named >= 0 && !rs_players_game_taken(player, names[named])) return GAME_MODES + named;
  char has[NAME];
  if ((mode == RS_MODS_MODE_MIC || mode == RS_MODS_MODE_DIRECT) && rs_players_game_has(player, has))
    for (int i = mode == RS_MODS_MODE_MIC ? direct : 0; i < (mode == RS_MODS_MODE_MIC ? n : direct); i++)
      if (!strcmp(names[i], has)) return GAME_MODES + i;
  if (named >= 0) saved[0] = 0;
  return -1;
}

// Worded as players 3 and 4's: a microphone as "Mic: <name>"
static void game_word(uint64_t s, int player, int place, char (*names)[NAME], int direct, const char *saved) {
  if (place >= 0 && place < GAME_MODES) {
    slider_text(s, GAME_MODE_WORD[place]);
    return;
  }
  const int mic = place >= 0 ? place - GAME_MODES >= direct
                             : (uint8_t)OV_GUEST(input_mode, (uint64_t)player) == RS_MODS_MODE_MIC;
  const char *name = place >= 0 ? names[place - GAME_MODES] : saved;
  char text[NAME], word[NAME + 8];
  snprintf(word, sizeof word, "%s%s", mic ? "Mic: " : "", shown(name, mic ? WIDE - 5 : WIDE, text));
  slider_text(s, *name ? word : "-");
}

static void fill_game_input(const uint8_t *page, int player) {
  uint64_t s = g_game_inputs ? slider(page, INPUT_ROW, player) : 0;
  if (!s) return;
  static char names[CHOICES][NAME], saved[NAME];
  int direct, n = game_choices(names, &direct);
  int place = game_place(player, names, direct, n, saved);
  g_game_shown[player] = place < 0 ? GAME_MODES - 1 : place;  // (none of the places: the slider at the modes' end)
  g_game_busy = 1;
  slide(s, (float)g_game_shown[player]);
  g_game_busy = 0;
  game_word(s, player, place, names, direct, saved);
}

// Player 2 has signed in as another: the game leaves a guitar the slot it has while that fits the mode, so the input
// this profile names is given to them here, where it is free, as a choice on the row does
static void game_take_named(int player) {
  static char names[CHOICES][NAME], saved[NAME];
  if (!g_game_inputs) return;
  int direct, n = game_choices(names, &direct);
  const int named = game_named(player, (uint8_t)OV_GUEST(input_mode, (uint64_t)player), names, direct, n, saved);
  if (named >= 0) rs_players_game_input(player, names[named]);
}

// What the game does when it has written a player's input mode: the tuning kept for the player goes, every input is
// bound again, and the player's sound and detector stop and start. Three functions of the Mac's; Learn & Play has the
// first in place, and the last in two parts.
static int has_mode_changed(void) {
  if (RS_G64()) return RC_ADDR(input_mode_changed) && RC_ADDR(input_apply_holder) && RC_ADDR(input_mode_apply);
  return RC_ADDR(tuning_save) && RC_ADDR(input_mode_stop) && RC_ADDR(input_mode_start);
}
static void mode_changed(int player) {
  const uint64_t input = player ? INPUT_P2 : 0;
  if (RS_G64()) {
    OV_GUEST(input_mode_changed, (uint64_t)player);
    OV_GUEST(input_mode_apply, OV_GUESTV(input_apply_holder, NULL, 0), input);
  } else {
    OV_GUEST(tuning_save, (uint64_t)player, 0);
    OV_GUEST(input_mode_stop, input);
    OV_GUEST(input_mode_start, input);
  }
}

// Whether a place is the player's to have, and theirs from then on: an input no other player has, which the guitar
// gets the slot of (the game keeps the slot a guitar has, so it is moved here, players.c); Real Tone Cable while there
// is a cable no other player has, or none at all; and Disconnected
static int game_can(int player, int place, char (*names)[NAME]) {
  if (place >= GAME_MODES) return rs_players_game_input(player, names[place - GAME_MODES]);
  return GAME_MODE[place] != RS_MODS_MODE_CABLE || rs_players_cable_free(player);
}

// It moved to a place: the guitar's slot is the input's, the profile gets the mode, and for an input its name as
// the Direct Connect input or the microphone, and the game puts the mode to work (it stops and starts the player's
// sound). Only a place other than the one shown is written, so a slider that tells of itself again changes nothing.
// The page asks whether the cables can be swapped as it fills a player's rows, so it fills them again: Swap Cable
// Assignment follows the change.
static void on_game_input(const uint8_t *page, uint64_t s, int player) {
  static char names[CHOICES][NAME], saved[NAME];
  if (g_game_busy) return;
  int direct, n = game_choices(names, &direct);
  const int last = GAME_MODES - 1 + n;
  int to = (int)lrintf(RC_LD(float, (const uint8_t *)RC_HOST(s) + RC_OFF(ui_slider_value)));
  int want = to < 0 ? 0 : to > last ? last : to;
  const void *mode = key(RC_GA(input_key_mode)), *name = key(RC_GA(input_key_direct)), *mic = key(RC_GA(input_key_mic));
  if (!mode || !name || !mic) want = g_game_shown[player];
  if (want != g_game_shown[player]) {
    // one another player has is passed over, on to the next free one, as for a player of ours; with none that way the
    // place stays
    const int step = want > g_game_shown[player] ? 1 : -1;
    while (want >= 0 && want <= last && !game_can(player, want, names)) want += step;
    if (want < 0 || want > last) want = g_game_shown[player];
    else if (want < GAME_MODES) rs_players_game_input(player, NULL);
  }
  if (want != g_game_shown[player]) {
    const char *input = want < GAME_MODES ? NULL : names[want - GAME_MODES];
    const int is_mic = input && want - GAME_MODES >= direct;
    char device[NAME];  // the profile has the device's name, by which the game finds it
    if (input)
      OV_GUEST(profile_set_string, (uint64_t)player, (uint64_t)(uintptr_t)(is_mic ? mic : name),
               string(rs_players_input_device(input, device)));
    OV_GUEST(profile_set_u8, (uint64_t)player, (uint64_t)(uintptr_t)mode,
             (uint64_t)(!input ? GAME_MODE[want] : is_mic ? RS_MODS_MODE_MIC : RS_MODS_MODE_DIRECT));
    mode_changed(player);
    if (input) rs_mods_logf("player %d input: %s, %s", player + 1, is_mic ? "Microphone" : "Direct Connect", input);
    else rs_mods_logf("player %d input: mode %d (%s)", player + 1, GAME_MODE[want], GAME_MODE_WORD[want]);
    g_game_shown[player] = want;
    if (page) fill_again(page, player, 0);
  }
  if (want != to) {
    g_game_busy = 1;
    slide(s, (float)want);
    g_game_busy = 0;
  }
  game_word(s, player, game_place(player, names, direct, n, saved), names, direct, saved);
}

// The name of the profile a player of the game's has signed in with, in `name` (NAME bytes), as the page puts it
// beside PLAYER 1: 0 with none
static int game_profile(int player, char *name) {
  name[0] = 0;
  uint64_t service = rs_g_signin();
  if (!service || (int32_t)OV_VCALL(service, RC_SLOT(signin_player), (uint64_t)player) == -1) return 0;
  rs_mods_text_begin(g_mem + STRING);
  rs_g_vcall_out(g_mem + STRING, service, (int)RC_SLOT(signin_name), (uint64_t)player);
  rs_mods_text_end(g_mem + STRING, name, NAME);
  return *name != 0;
}

// Player 2's PROFILE: the one chosen that is to be signed in once the slider rests, and the frames until then
#define SECOND 1       // Player 2
#define REST_FRAMES 45
static char g_second[NAME], g_second_last[NAME];  // (and the last one signed in on the page)
static int g_second_able, g_second_rest, g_second_signing;
static quiet_rows g_second_rows;

// The profile Player 2 is about to have, or null
static const char *second_coming(void) { return *g_second ? g_second : rs_players_signing_in(); }

// The player, counted from 0, other than `player` who has the profile of that name; -1 for none
static int profile_holder(const char *profile, int player) {
  static char name[NAME];
  if (player != SECOND && second_coming() && !strcmp(second_coming(), profile)) return SECOND;
  for (int p = 0; g_signed && p < RS_PLAYERS_GAME; p++)
    if (p != player && game_profile(p, name) && !strcmp(name, profile)) return p;
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_GAME + rs_players_more(); p++) {
    const char *has = p != player ? rs_players_profile(p) : NULL;
    if (has && !strcmp(has, profile)) return p;
  }
  return -1;
}

// A player of ours has no profile any more, nor has the one after them
static void put_out(const uint8_t *page, int player) {
  for (int p = player; p < RS_PLAYERS_GAME + rs_players_more(); p++) {
    if (!rs_players_profile(p)) continue;
    listen_end(p - RS_PLAYERS_GAME);  // (while they still have the input)
    rs_players_choose(p, NULL);
    uint64_t s = slider(page, PROFILE_ROW, p);
    if (s) slide(s, 0.0f);
  }
}

// The other way round: players 1 and 2 choose theirs from the game's own list, which knows nothing of the players
// here, and a switch can name one of theirs. The profile is the game's player's, who saves it, and ours is out.
static void profiles_apart(const uint8_t *page) {
  if (!g_profiles || !g_signed) return;
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_GAME + rs_players_more(); p++) {
    const char *has = rs_players_profile(p);
    int holder = has ? profile_holder(has, p) : -1;
    if (holder < 0) continue;
    const int out = holder > p ? holder : p;  // (of two of ours the later one)
    rs_mods_logf("player %d is out: the profile is player %d's", out + 1, (holder > p ? p : holder) + 1);
    put_out(page, out);
    rs_players_saved_chose_profile(out);  // nor in the next run
    rs_mods_logf("players: %d playing", rs_players_playing());
  }
}

// A player's PROFILE moved to a place: the profile there is read into the player's, whose rows are filled again;
// and the place is worded, by the name of the profile the player now has. The first place is no profile, and that is
// who plays: a player with a profile is in, one with none is out. They stay in order: Player 4 has a profile only
// while Player 3 has one, and loses it with Player 3's. A profile another player has, or one that can't be read, is
// passed over, on to the next one on that way; with none that way the place stays.
static void on_profile(const uint8_t *page, uint64_t s, int player) {
  static char names[PROFILES][NAME];
  static int busy;  // (setting a slider comes here again, for this one and for each of the rows filled)
  if (!busy) {
    int n = rs_players_saved(names, PROFILES);
    if (n < 0) n = 0;
    int to = (int)lrintf(RC_LD(float, (const uint8_t *)RC_HOST(s) + RC_OFF(ui_slider_value))), at = profile_place(player, names, n);
    int want = to > n ? n : to < 0 ? 0 : to;
    if (want && player > RS_PLAYERS_GAME && !rs_players_profile(player - 1)) want = 0;
    busy = 1;
    if (want != at) {
      const int step = want > at ? 1 : -1;
      while (want >= 1 && want <= n &&
             (profile_holder(names[want - 1], player) >= 0 || !rs_players_choose(player, names[want - 1])))
        want += step;
      if (want > n) {
        want = at;
      } else if (want) {
        fill_again(page, player, 1);
        fill_max(page, player);
      } else {
        put_out(page, player);
      }
      rs_mods_logf("players: %d playing", rs_players_playing());
      rs_players_saved_chose_profile(player);
    }
    if (want != to) slide(s, (float)want);
    busy = 0;
  }
  const char *now = rs_players_profile(player);
  slider_text(s, now ? now : "-");
}

// Player 2's PROFILE. The name it shows: the one that is coming, else the one signed in
static const char *second_name(void) {
  static char name[NAME];
  return second_coming() ? second_coming() : game_profile(SECOND, name) ? name : NULL;
}

static int second_place(char (*names)[NAME], int n) {
  const char *now = second_name();
  for (int k = 0; now && k < n; k++)
    if (!strcmp(names[k], now)) return k + 1;
  return 0;
}

static void fill_second(const uint8_t *page) {
  uint64_t s = g_second_able ? slider(page, PROFILE_ROW, SECOND) : 0;
  if (!s) return;
  static char names[PROFILES][NAME];
  int n = rs_players_saved(names, PROFILES);
  slide(s, (float)second_place(names, n < 0 ? 0 : n));
}

// The page is built: the profile of its last visit, unless another player has it by now, where nobody is signed in
static void second_shown(const uint8_t *page) {
  static char name[NAME];
  rs_players_sign_in_forget();
  *g_second = 0;
  g_second_signing = 0;
  if (!g_second_able || !slider(page, PROFILE_ROW, SECOND)) return;
  if (*g_second_last && !game_profile(SECOND, name) && profile_holder(g_second_last, SECOND) < 0) {
    snprintf(g_second, sizeof g_second, "%s", g_second_last);
    g_second_rest = 1;
  }
  fill_second(page);
}

// It moved to a place: the profile there, or the next one on that way no other player has, is Player 2's once the
// slider rests. There is no way back to none, and no change while one is being signed in.
static void on_second(uint64_t s) {
  static char names[PROFILES][NAME];
  static int busy;
  if (!busy) {
    int n = rs_players_saved(names, PROFILES);
    if (n < 0) n = 0;
    int to = (int)lrintf(RC_LD(float, (const uint8_t *)RC_HOST(s) + RC_OFF(ui_slider_value))), at = second_place(names, n);
    int want = g_second_signing ? at : to > n ? n : to < 0 ? 0 : to;
    const int step = want > at ? 1 : -1;
    if (want != at) {
      while (want >= 1 && want <= n && profile_holder(names[want - 1], SECOND) >= 0) want += step;
      if (want < 1 || want > n) want = at;
    }
    if (want != at) {
      snprintf(g_second, sizeof g_second, "%s", names[want - 1]);
      g_second_rest = REST_FRAMES;
    }
    busy = 1;
    if (want != to) slide(s, (float)want);
    busy = 0;
  }
  const char *now = second_name();
  slider_text(s, now ? now : "-");
}

// One of the page's strings as text, in `out` (its room `n`)
static void page_text(const uint8_t *s, char *out, size_t n) {
  const uint8_t *end = s + RC_OFF(efd_str_size);
  const char *from = rc_mod_ptr(s + RC_OFF(efd_str_inline)) == (const void *)end ? (const char *)s : rc_mod_ptr(s);
  const char *to = rc_mod_ptr(end);
  snprintf(out, n, "%.*s", from && to > from ? (int)(to - from) : 0, from ? from : "");
}

// The focus of a page of the menus, "Buttons.<id>.States": is it on the button of that id?
static int focus_on(const uint8_t *page, const char *id) {
  char focus[64];
  page_text(page + RC_OFF(menu_page_focus), focus, sizeof focus);
  return strstr(focus, id) != NULL;
}

// The way of Up and Down over the rows. The page lists the rows by the whole part of their place in the order, and
// those of a player share the five places the game's five had (the overlay's _players_places), so two that have the
// same whole part come in any order. Here each player's are put as the movie draws them: in the list of ids the steps
// go through, the ids of their rows among themselves. 0 while the page has no list yet.
static int g_order_due;

static int rows_in_order(const uint8_t *page) {
  static const char *const ROW[] = {PROFILE_ROW, INPUT_ROW, "Instrument", "Hand", "HeadStock", "Strings", MAX_ROW};
  enum { ROWS = sizeof ROW / sizeof *ROW };
  if (!RC_HAS_OFF(menu_page_focus_lists)) return 1;
  const size_t word = (size_t)rc_guest_ptr_size, size = (size_t)RC_OFF(efd_str_inline) + word;
  const uint8_t *ids = page + RC_OFF(menu_page_focus_lists) + 3 * word;  // after the keys' vector
  uint8_t *from = rc_mod_ptr(ids), *to = rc_mod_ptr(ids + word);
  if (!from || to <= from) return 0;
  for (int p = 1; p <= RS_PLAYERS_GAME + RS_PLAYERS_MORE; p++) {
    uint8_t *last = NULL;
    for (int k = 0; k < ROWS; k++) {
      char id[40], text[64];
      snprintf(id, sizeof id, "Buttons.%sP%d.States", ROW[k], p);
      uint8_t *at = from;
      for (; at < to; at += size) {
        page_text(at, text, sizeof text);
        if (!strcmp(text, id)) break;
      }
      if (at >= to) continue;
      // it belongs after the last one: from before it, it goes there, and those between move up (the strings are too
      // long to be in their own place, so their words can be moved)
      if (last && at < last) {
        uint8_t moved[64];
        memcpy(moved, at, size);
        memmove(at, at + size, (size_t)(last - at));
        memcpy(last, moved, size);
        at = last;
      }
      last = at;
    }
  }
  return 1;
}

// Each frame of the game's page: a choice that has rested is signed in, and what came of it is shown
static void second_frame(uint8_t *page) {
  static char now[NAME];
  if (!g_second_signing) {
    if (!*g_second || (--g_second_rest > 0 && focus_on(page, PROFILE_ROW "P2"))) return;
    const int same = game_profile(SECOND, now) && !strcmp(now, g_second);
    if (!same && rs_players_sign_in(g_second)) {
      rows_quiet(page, SECOND, &g_second_rows);
      g_second_signing = 1;
    }
    *g_second = 0;
    if (!same && !g_second_signing) fill_second(page);  // (not in the game's list)
    return;
  }
  const int came = rs_players_sign_in_frame();
  if (!came) return;
  g_second_signing = 0;
  for (int k = 0; k < GAME_ROWS_N; k++) row_tells(&g_second_rows, k);
  if (came > 0) {
    game_profile(SECOND, g_second_last);
    game_take_named(SECOND);
    mode_changed(SECOND);
  }
  fill_again(page, SECOND, came > 0);
  fill_max(page, SECOND);
  fill_game_input(page, SECOND);
  fill_second(page);
}

// CONTINUE on the game's page goes on once Player 2 is there
static int before_options_select(rc_ctx *c, void *user) {
  (void)user;
  static char name[NAME];
  OV_ARGS(a, c);
  const uint8_t *page = OV_PTR(a, const uint8_t);
  if (!page || !rs_players_more() || !mem() || !focus_on(page, "Buttons.ready.") ||
      !slider(page, PROFILE_ROW, SECOND) || (!second_coming() && game_profile(SECOND, name)))
    return 0;
  rs_mods_logf("players: CONTINUE waits for Player 2's profile");
  ov_ret_void(c);
  return 1;
}

// A slider of the page changed (and each one as it is filled): ours goes to its player's profile
static void on_row(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *s = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_row_slider);
  if (!s || !rs_players_more() || !mem()) return;
  uint64_t definition = rs_g_ptr(s + RC_OFF(ui_control_definition));
  if (!definition) return;
  char id[RS_MODS_TEXT] = "";
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "ID");
  rs_mods_text_begin(g_mem + STRING);
  OV_GUEST(json_get_text, RC_GUEST(g_mem + STRING), definition, RC_GUEST(g_mem + KEYTEXT));
  rs_mods_text_end(g_mem + STRING, id, sizeof id);
  if (*id) rs_players_saved_moved(id[strlen(id) - 1] - '1');
  size_t n = strlen(MAX_ROW "P"), m = strlen(PROFILE_ROW "P"), in = strlen(INPUT_ROW "P");
  if (!strncmp(id, PROFILE_ROW "P", m) && g_profiles && id[m] > '0' + RS_PLAYERS_GAME &&
      id[m] <= '0' + RS_PLAYERS_GAME + rs_players_more() && !id[m + 1]) {
    const uint8_t *page = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_row_page);
    if (page) on_profile(page, RC_GUEST(s), id[m] - '1');
    return;
  }
  if (!strcmp(id, PROFILE_ROW "P2") && g_second_able) {
    on_second(RC_GUEST(s));
    return;
  }
  if (!strncmp(id, INPUT_ROW "P", in) && g_game_inputs && id[in] >= '1' && id[in] <= '0' + RS_PLAYERS_GAME && !id[in + 1]) {
    on_game_input((const uint8_t *)(uintptr_t)rc_mid_get(f, g_row_page), RC_GUEST(s), id[in] - '1');
    return;
  }
  if (!strncmp(id, INPUT_ROW "P", in) && g_profiles && id[in] > '0' + RS_PLAYERS_GAME &&
      id[in] <= '0' + RS_PLAYERS_GAME + rs_players_more() && !id[in + 1]) {
    on_input(RC_GUEST(s), id[in] - '1');
    return;
  }
  if (strncmp(id, MAX_ROW "P", n) || id[n] < '1' || id[n] >= '1' + RS_PLAYERS_GAME + RS_PLAYERS_MORE || id[n + 1]) return;
  int on = RC_LD(float, s + RC_OFF(ui_slider_value)) >= 0.5f;
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", MAX_KEY);
  OV_GUEST(profile_set_bool, (uint64_t)(id[n] - '1'), RC_GUEST(g_mem + KEYTEXT), (uint64_t)on);
}

// The handler marks the player of a row that changed, a byte for each of the game's two, and the next players' rows have
// theirs: past the two, Learn & Play keeps the first meter (the Mac game has room there). Theirs is not marked: their
// profiles are written by players.c, not by the marks
static int g_marked_player = -1, g_marked_skip = -1;
static void on_marked(rc_mid_frame *f, void *user) {
  (void)user;
  if ((uint32_t)rc_mid_get(f, g_marked_player) >= RS_PLAYERS_GAME) f->go = g_marked_skip;
}

static int marks_start(void) {
  int marked = rc_mid_add_name("players_row_marked", on_marked, NULL);
  return marked >= 0 && !rc_mid_is_none(marked) && (g_marked_player = rc_mid_value(marked, "player")) >= 0 &&
         (g_marked_skip = rc_mid_cont(marked, "skip")) >= 0;
}

static const char *g_last_options = "MP_Options";  // the last of the options' pages that was shown

static const char *next_page(void) { return rs_players_more() > 1 ? "MP_Options34" : "MP_Options3"; }

static void on_options(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *page = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_page_value);
  int more = rs_players_more();
  if (!page || !more || !mem()) return;
  g_order_due = 1;
  uint64_t rows = rs_g_ptr(page + RC_OFF(mp_options_buttons));
  if (!find(rows, "NameP3")) {  // the game's page: on to the next players' where the overlay has one
    uint64_t action = find(find(rows, "ready"), "OnSelect");
    if (find(action, "Players")) set_text(action, "StageId", next_page());
    g_last_options = "MP_Options";
    for (int player = 0; player < RS_PLAYERS_GAME; player++) {
      fill_max(page, player);
      fill_game_input(page, player);
    }
    second_shown(page);
    return;
  }
  g_last_options = next_page();
  rs_players_inputs_shown();
  for (int i = 0; i < more; i++) {
    int player = RS_PLAYERS_GAME + i;
    char row[16], label[NAME + 16];
    OV_GUEST(mp_options_player_rows, RC_GUEST(page), (uint64_t)player);
    fill_max(page, player);
    fill_input(page, player);
    if (fill_profile(page, player)) continue;
    // the game's name of a player is beside the row's label, by a text the movie has for players 1 and 2 alone:
    // on a page without the row PROFILE the name of the profile read for this one goes into the label
    const char *name = rs_players_profile(player);
    snprintf(row, sizeof row, "NameP%d", player + 1);
    uint64_t r = name ? find(rows, row) : 0;
    if (!r) continue;
    snprintf(label, sizeof label, "PLAYER %d - %s", player + 1, name);
    set_text(r, "Label", label);
  }
}

// The page is about to read the level of a meter's input (`user`: the first or the second meter)
static int g_meter_page[2], g_meter_meter[2], g_meter_input[2];

// A meter's graph drawn: the flag of its renderer's click, which Learn & Play sets in place
static int has_meter_on(void) {
  if (RS_G64()) return RC_ADDR(intensity_meter_on) != 0;
  return RC_HAS_OFF(intensity_meter_renderer) && RC_HAS_OFF(intensity_renderer_click) && RC_HAS_OFF(intensity_click_on);
}
static void meter_on(const uint8_t *meter) {
  if (RS_G64()) {
    OV_GUEST(intensity_meter_on, RC_GUEST(meter));
    return;
  }
  const uint64_t renderer = rs_g_ptr(meter + RC_OFF(intensity_meter_renderer));
  const uint64_t click = renderer ? rs_g_ptr((const uint8_t *)RC_HOST(renderer) + RC_OFF(intensity_renderer_click)) : 0;
  if (click) RC_ST(uint8_t, (uint8_t *)RC_HOST(click) + RC_OFF(intensity_click_on), 1);
}

static void on_meter(rc_mid_frame *f, void *user) {
  const int k = user != NULL;
  const uint8_t *page = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_meter_page[k]);
  const uint8_t *meter = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_meter_meter[k]);
  if (!page || !meter || !rs_players_more() || !mem()) return;
  if (find(rs_g_ptr(page + RC_OFF(mp_options_buttons)), "NameP3")) {
    rc_mid_set(f, g_meter_input[k], (uint64_t)rs_players_input(RS_PLAYERS_GAME + k));
    listen(k);
  } else if (!k && g_second_able) {
    second_frame((uint8_t *)(uintptr_t)page);
  }
  meter_on(meter);
  if (!k && g_order_due && rows_in_order(page)) g_order_due = 0;
  static unsigned frames;  // twice a second is soon enough for a profile a player of the game's has chosen
  if (!k && ++frames % 30 == 0) profiles_apart(page);
}

static int meter_values(int k, int page, int meter, int input) {
  g_meter_page[k] = page, g_meter_meter[k] = meter, g_meter_input[k] = input;
  return page >= 0 && meter >= 0 && input >= 0;
}

static int meters_start(void) {
  static int second;  // (its address is the second meter's `user`)
  if (!has_meter_on()) return 0;
  int one = rc_mid_add_name("mp_options_meter1", on_meter, NULL);
  if (one < 0 || rc_mid_is_none(one) ||
      !meter_values(0, rc_mid_value(one, "page"), rc_mid_value(one, "meter"), rc_mid_value(one, "input")))
    return 0;
  int two = rc_mid_add_name("mp_options_meter2", on_meter, &second);
  return two >= 0 && !rc_mid_is_none(two) &&
         meter_values(1, rc_mid_value(two, "page"), rc_mid_value(two, "meter"), rc_mid_value(two, "input"));
}

// "Can the cables be swapped?": no, unless players 1 and 2 are both on a Real Tone Cable and two are there. With that
// the game answers.
static int swap_for_none(void) {
  if (!rs_players_more()) return 0;
  static char names[INPUTS][NAME];
  int cables = 0, n = rs_players_inputs(names, INPUTS);
  if (n < 0) return 0;
  for (int k = 0; k < n; k++) cables += strstr(names[k], "Rocksmith USB") != NULL;  // the game's own test of a name
  return cables < 2 || (uint8_t)OV_GUEST(input_mode, 0) != RS_MODS_MODE_CABLE ||
         (uint8_t)OV_GUEST(input_mode, 1) != RS_MODS_MODE_CABLE;
}

static int before_can_swap(rc_ctx *c, void *user) {
  (void)user;
  if (!swap_for_none()) return 0;
  ov_ret_u32(c, 0);
  return 1;
}

// Learn & Play has the question in place at four: the two modes, about to be compared with each other and then with
// "not set" (and Disconnected), which is no. Player 1's is made "not set", so it is no whatever Player 2's is.
#define MODE_NOT_SET 4
#define SWAPS 4
static const struct {
  const char *name, *value;
} g_swap[SWAPS] = {{"cables_swap_main", "mode"}, {"cables_swap_footer", "mode"}, {"cables_swap_button", "mode"},
                   {"cables_swap", "mode"}};
static int g_swap_mode[SWAPS];

static void on_can_swap(rc_mid_frame *f, void *user) {
  if (swap_for_none()) rc_mid_set(f, *(const int *)user, MODE_NOT_SET);
}

static int swap_start(void) {
  if (RC_ADDR(cables_can_swap)) return !rc_hook_add_name("cables_can_swap", before_can_swap, NULL, NULL);
  for (int k = 0; k < SWAPS; k++) {
    const int at = rc_mid_add_name(g_swap[k].name, on_can_swap, &g_swap_mode[k]);
    if (at < 0 || rc_mid_is_none(at) || (g_swap_mode[k] = rc_mid_value(at, g_swap[k].value)) < 0) return 0;
  }
  return 1;
}

// "Is Player 2 on a Real Tone Cable?": the Multiplayer screens ask it as they are built, and of a player who is not
// they keep the mode, to give back as Multiplayer is left, and write Real Tone Cable. With INPUT on the options the
// player has chosen there, so whatever the row can say is left as it is: Disconnected too, which the fix for two
// players on any input (mods.c) leaves to the game, as without the row a player with no input can't play. Learn & Play
// has the question in place in input_p2_force_cable, whose native function asks the same (win32_overrides.c).
int rs_players_keeps_mode(uint8_t mode) {
  return g_game_inputs && rs_players_more() && mode != RS_MODS_MODE_CABLE && mode <= RS_MODS_MODE_DIRECT;
}

static int before_is_cable(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (!rs_players_more() || OV_U32(a) != RS_MODS_PLAYER_2) return 0;
  if (!rs_players_keeps_mode((uint8_t)OV_GUEST(input_mode, RS_MODS_PLAYER_2))) return 0;
  ov_ret_u32(c, 1);
  return 1;
}

// The game's warnings of two Real Tone Cables ("We don't know which cable you are using. Disconnect one"): with
// players of ours each player has chosen an input, so neither is true. Its screen asks too_many_inputs at two places
// (0x1000e11a0): before the dialog "TooManyGuitarInputs" of a player on a cable, where no keeps it shut, and before
// the notice 34872, which it shows when the answer is no and a byte of its own is set, which is cleared here (the
// screen is in r13 there, in ebx in Learn & Play, a register a hook sees as the game has it). Elsewhere, and with
// two playing (the switch set or not), the answer is the game's. (The return address is the image's in Learn & Play,
// and where the image is mapped on the Mac: RC_HOST makes both the mapped one.)
static int before_too_many(rc_ctx *c, void *user) {
  (void)user;
  if (rs_players_playing() <= RS_PLAYERS_GAME) return 0;
  const uint64_t ret = (uint64_t)(uintptr_t)RC_HOST(RC_RET_ADDR(c));
  const uint64_t screen = RS_G64() ? c->r[13] : (uint32_t)c->r[3];
  if (ret == RC_GA(two_cables_notice_ret) && screen)
    *(uint8_t *)RC_HOST(screen + (uint64_t)RC_OFF(two_cables_notice_due)) = 0;
  else if (ret != RC_GA(two_cables_dialog_ret))
    return 0;
  ov_ret_u32(c, 0);
  return 1;
}

// The Multiplayer menu has asked the game which of its entries are open
typedef struct { int session, others; } main_values;

static void on_main(rc_mid_frame *f, void *user) {
  const main_values *v = user;
  if (rs_players_playing() <= RS_PLAYERS_GAME) return;
  rc_mid_set(f, v->session, 1);  // locked
  rc_mid_set(f, v->others, 0);   // not open
}

// One of its entries is chosen: the locked ones are passed by.
static int before_main_select(rc_ctx *c, void *user) {
  (void)user;
  static const char *const LOCKED[] = {  // the entries for two players
      "playSessionModeMP", "playH2H", "playDuet",
  };
  OV_ARGS(a, c);
  const uint8_t *page = OV_PTR(a, const uint8_t);
  if (!page || rs_players_playing() <= RS_PLAYERS_GAME) return 0;
  for (size_t k = 0; k < sizeof LOCKED / sizeof *LOCKED; k++)
    if (focus_on(page, LOCKED[k])) {
      rs_mods_logf("players: %s is for two, and %d play", LOCKED[k], rs_players_playing());
      ov_ret_void(c);
      return 1;
    }
  return 0;
}

// Escape on the Multiplayer menu, which goes to the stage its definition names: the options' last page
static int before_main_back(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint8_t *page = OV_PTR(a, const uint8_t);
  if (!page || !rs_players_more() || !mem()) return 0;
  uint64_t controller = find(rs_g_ptr(page + RC_OFF(menu_page_definition)), "Controller");
  if (controller) set_text(controller, "BackStage", g_last_options);
  return 0;
}

static int main_start(void) {
  static main_values build, up, down;
  if (!RC_HAS_OFF(menu_page_focus) || !RC_HAS_OFF(efd_str_size) || !RC_HAS_OFF(efd_str_inline) ||
      rc_hook_add_name("mp_main_select", before_main_select, NULL, NULL))
    return 0;
  int b = rc_mid_add_name("mp_main_build", on_main, &build);
  if (b < 0 || rc_mid_is_none(b)) return 0;
  build = (main_values){rc_mid_value(b, "session_locked"), rc_mid_value(b, "others_open")};
  int u = rc_mid_add_name("mp_main_up", on_main, &up);
  if (u < 0 || rc_mid_is_none(u)) return 0;
  up = (main_values){rc_mid_value(u, "session_locked"), rc_mid_value(u, "others_open")};
  int d = rc_mid_add_name("mp_main_down", on_main, &down);
  if (d < 0 || rc_mid_is_none(d)) return 0;
  down = (main_values){rc_mid_value(d, "session_locked"), rc_mid_value(d, "others_open")};
  return 1;
}

// --- the main menu's MULTIPLAYER ------------------------------------------------------------------------------
// (main menu) -> whether a button's access changed: each frame the game sees what Player 1 may open, and with their
// input Disconnected it closes MULTIPLAYER (and the Tone Designer), as its Multiplayer has an input for nobody but by
// the profile. Ours has an INPUT row for each player on its options, the first's too, so MULTIPLAYER stays open: what
// the game wrote for that button is written over whenever it wrote. What it keeps of its own answer is left alone,
// so it writes again only when something changes; it asks that answer again as a button is pressed, and for the
// time of a press it says open.
static _Thread_local uint64_t g_main_menu;
static int before_access(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_main_menu = RS_G_ARG(a);
  return 0;
}
static void after_access(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0], menu = g_main_menu;
  g_main_menu = 0;
  if (!(uint8_t)was || !menu || !mem()) return;
  const uint64_t data = rs_g_ptr((const uint8_t *)RC_HOST(menu) + RC_OFF(ui_stage_data));
  const uint64_t button = data ? find(find(data, "Buttons"), "multiplayer") : 0;
  if (button) {
    set_bool(button, "Disabled", 0);
    set_bool(button, "DisableAccess", 0);
  }
  c->r[0] = was;
}

// MULTIPLAYER's way by the game's profile screen, for Player 2's profile. The overlay gave its action another name
// (edit_players_main), as the options have PROFILE for it; but that row has the saved profiles alone. Where it has
// none for Player 2 (each one is somebody's, or there are more than it has places for) the action gets its name back
// before the game looks for it, and Player 2 chooses on that screen, which also makes a new one.
#define ASKS "OnSelectMP"
#define ASKS_KEPT "OnSelectMPKept"

static int second_can_choose(void) {
  static char names[PROFILES + 1][NAME];
  const int n = g_second_able ? rs_players_saved(names, PROFILES + 1) : 0;
  if (n > PROFILES) return 0;
  for (int k = 0; k < n; k++)
    if (profile_holder(names[k], SECOND) < 0) return 1;
  return 0;
}

static void second_way(const uint8_t *menu) {
  if (!rs_players_more() || !mem() || !RC_ADDR(json_object_set) || !RC_ADDR(json_object_remove) ||
      !RC_HAS_OFF(json_node_copy_slot) || !RC_HAS_OFF(menu_page_focus) || !focus_on(menu, "Buttons.multiplayer."))
    return;
  const uint64_t button = find(rs_g_ptr(menu + RC_OFF(mp_options_buttons)), "multiplayer");
  const uint64_t way = find(button, ASKS_KEPT);
  if (!way) return;
  const int asks = !second_can_choose();
  if (asks == (find(button, ASKS) != 0)) return;
  uint8_t *value = g_mem + OUT, *key = g_mem + KEY;
  memset(g_mem, 0, KEYTEXT);
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", ASKS);
  rs_g_key(key, (const char *)g_mem + KEYTEXT);
  if (asks) {
    rs_g_copy(value, way);  // (one object is a member of one other)
    const uint64_t copy = rs_g_ptr(value);
    if (copy) {
      OV_GUEST(json_object_set, button, RC_GUEST(key), RC_GUEST(value));  // (it takes a reference of its own)
      OV_VCALL(copy, RC_SLOT(json_node_release));
    }
    rs_mods_logf("players: no saved profile on the options for Player 2: the game's screen asks for one");
  } else {
    OV_GUEST(json_object_remove, button, RC_GUEST(key));
  }
  rs_g_key_free(key);
}

// (main menu, ...): a button is pressed
static _Thread_local uint8_t *g_closed;
static int before_select(rc_ctx *c, void *user) {
  (void)user;
  g_closed = NULL;
  OV_ARGS(a, c);
  uint8_t *menu = OV_PTR(a, uint8_t);
  if (!menu) return 0;
  second_way(menu);
  uint8_t *closed = menu + RC_OFF(main_menu_multiplayer_closed);
  if (!*closed) return 0;
  *closed = 0;
  g_closed = closed;
  return 0;
}
static void after_select(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (g_closed) *g_closed = 1;
  g_closed = NULL;
}

void rs_players_menu_start(void) {
  static int started;  // once: the hook stays, and does nothing without players
  if (started || !rs_players_more()) return;
  started = -1;
  if (RC_ADDR(mp_options_player_rows) && RC_ADDR(json_find) && rs_g_has_keys() && RC_ADDR(json_set_text) &&
      RC_HAS_OFF(mp_options_buttons) && RC_HAS_OFF(json_node_release_slot) && marks_start()) {
    // (the next players' page gives the game's handler their rows: it is shown only with their marks kept out)
    int point = rc_mid_add_name("players_options", on_options, NULL);
    if (point >= 0 && !rc_mid_is_none(point) && (g_page_value = rc_mid_value(point, "page")) >= 0) started = 1;
  }
  // our own row: without one of its names the pages are as they were, the row shown and not kept
  if (started > 0 && RC_ADDR(ui_find) && RC_ADDR(ui_slider_set) && RC_ADDR(ui_slider_refresh) && RC_ADDR(profile_get_bool) &&
      RC_ADDR(profile_set_bool) && RC_ADDR(json_get_text) && RC_HAS_OFF(ui_control_definition) && RC_HAS_OFF(ui_slider_value)) {
    int point = rc_mid_add_name("players_options_row", on_row, NULL);
    if (point >= 0 && !rc_mid_is_none(point) && (g_row_page = rc_mid_value(point, "page")) >= 0 &&
        (g_row_slider = rc_mid_value(point, "slider")) >= 0)
      g_rows = 1;
  }
  g_profiles = g_rows && RC_ADDR(ui_slider_text) && RC_ADDR(mp_options_row_changed) && RC_HAS_OFF(ui_slider_changed);
  g_signed = g_profiles && rs_g_has_signin() && RC_HAS_OFF(signin_player_slot) && RC_HAS_OFF(signin_name_slot);
  g_game_inputs = g_profiles && RC_ADDR(input_mode) && RC_ADDR(input_profile_string) && RC_ADDR(profile_set_u8) &&
                  RC_ADDR(profile_set_string) && has_mode_changed() && RC_ADDR(input_key_mode) && RC_ADDR(input_key_direct) &&
                  RC_ADDR(input_key_mic);
  g_second_able = g_signed && g_game_inputs && RC_HAS_OFF(menu_page_focus) && RC_HAS_OFF(efd_str_size) &&
                  RC_HAS_OFF(efd_str_inline) && rs_players_sign_in_start() &&
                  !rc_hook_add_name("mp_options_select", before_options_select, NULL, NULL);
  if (started > 0 && g_game_inputs && (!RC_ADDR(json_set_bool) || !RC_HAS_OFF(ui_stage_data) ||
                                       !RC_HAS_OFF(main_menu_multiplayer_closed) ||
                                       rc_hook_add_name("main_menu_access", before_access, after_access, NULL) ||
                                       rc_hook_add_name("main_menu_select", before_select, after_select, NULL)))
    rs_mods_logf("players: MULTIPLAYER stays closed while Player 1's input is Disconnected (a name is missing)");
  if (started > 0 && !g_second_able)
    rs_mods_logf("players: Player 2's profile can't be chosen on the options (a name or a hook point is missing)");
  if (started > 0 && !meters_start()) rs_mods_logf("players: no meters of players 3 and 4 (a name or a mid point is missing)");
  if (started > 0 && !main_start())
    rs_mods_logf("players: the Multiplayer menu has every entry with more than two (a name or a mid point is missing)");
  if (g_game_inputs && !swap_start())
    rs_mods_logf("players: Swap Cable Assignment is the game's (a hook point or a mid point is missing)");
  if (RS_G64() && g_game_inputs && rc_hook_add_name("input_mode_is_cable", before_is_cable, NULL, NULL))
    rs_mods_logf("players: Player 2 is put on a Real Tone Cable from Disconnected (a hook point is missing)");
  if (started > 0 && (!RC_ADDR(two_cables_dialog_ret) || !RC_ADDR(two_cables_notice_ret) ||
                      !RC_HAS_OFF(two_cables_notice_due) || rc_hook_add_name("too_many_inputs", before_too_many, NULL, NULL)))
    rs_mods_logf("players: the game's warnings of two Real Tone Cables stay (a name or a hook point is missing)");
  if (started > 0 && (!RC_HAS_OFF(menu_page_definition) || rc_hook_add_name("mp_main_back", before_main_back, NULL, NULL)))
    rs_mods_logf("players: back from the Multiplayer menu is the first page of the options (a name or a hook point is missing)");
  if (started > 0 && !g_rows) rs_mods_logf("players: no Override to Max on the options (a name or the mid point is missing)");
  if (started < 0) rs_mods_logf("players: no options page for players 3 and 4 (a name or the mid point is missing)");
}
