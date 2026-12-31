// Who plays, and what, for the mods (runtime/rc_player.h). One source for both editions, built as a mod is. The song games
// are highway.c's, the notes judged game_state.c's; what the profile has is asked of the game.
#include <stdio.h>
#include <string.h>

#include "highway.h"
#include "player_info.h"
#include "rc_mod.h"
#include "rc_player.h"

static struct { int32_t hits, misses, streak, best; } g_n[RC_PLAYERS];

static void on_game(const rc_game_event *e, void *user) {
  (void)user;
  if (e->kind == RC_GAME_SONG_START) memset(g_n, 0, sizeof g_n);
  if (e->kind != RC_GAME_NOTE || !e->note || !e->note->counted) return;
  int p = e->note->player;
  if (p < 0 || p >= RC_PLAYERS) return;
  if (!e->note->hit) {
    g_n[p].misses++, g_n[p].streak = 0;
  } else {
    g_n[p].hits++;
    if (++g_n[p].streak > g_n[p].best) g_n[p].best = g_n[p].streak;
  }
}

int rc_player_follow(void) {
  static int state;
  if (!state) state = rs_highway_follow() || rc_game_on(RC_GAME_SONG_START | RC_GAME_NOTE, on_game, NULL) ? -1 : 1;
  return state > 0 ? 0 : -1;
}

static void of_the_song(rc_player *p) {
  const char *song = rs_player_song(p->player);
  p->time = RC_LD(float, rs_player_game(p->player) + RC_OFF(song_part_time));
  p->hits = g_n[p->player].hits, p->misses = g_n[p->player].misses;
  p->streak = g_n[p->player].streak, p->best = g_n[p->player].best;
  p->phrase = rs_player_phrase(p->player, p->time, &p->level, &p->most);
  if (!song) return;
  if (RC_HAS_OFF(sng_song_capo)) {
    uint8_t capo = RC_LD(uint8_t, song + RC_OFF(sng_song_capo));
    p->capo = capo == 0xff ? 0 : capo;
  }
  if (RC_HAS_OFF(sng_song_tuning)) {
    const char *at = song + RC_OFF(sng_song_tuning);
    const char *b = rc_mod_ptr(at + RC_OFF(std_vector_begin)), *e = rc_mod_ptr(at + RC_OFF(std_vector_end));
    p->strings = b && e > b ? (int)((e - b) / 2) : 0;
    for (int s = 0; s < p->strings && s < RC_NOTE_STRINGS; s++) p->tuning[s] = RC_LD(int16_t, b + 2 * s);
  }
}

int rc_player_get(int player, rc_player *out) {
  if (!out || out->size < 2 * sizeof(uint32_t) || player < 0 || player >= RC_PLAYERS) return -1;
  rc_player p = {.size = out->size < sizeof p ? out->size : sizeof p, .player = player, .input = -1};
  if (RC_ADDR(player_instrument)) {
    uint32_t kind = (uint32_t)OV_GUEST(player_instrument, (uint64_t)player);
    p.instrument = kind == 1 || kind == 2 ? (int32_t)kind : 0;
  }
  if (RC_ADDR(input_mode)) {
    uint8_t mode = (uint8_t)OV_GUEST(input_mode, (uint64_t)player);
    p.input = mode <= RC_INPUT_DIRECT ? mode : -1;
  }
  p.playing = rs_player_game(player) != NULL;
  if (p.playing) of_the_song(&p);
  memcpy(out, &p, p.size);
  return 0;
}

// The game's detector has it, one for each player's input: 0 for none, 255 (in its low byte) as a note ends
int rc_player_heard(int player) {
  if (player < 0 || player >= RC_PLAYERS || !RC_HAS_OFF(detector_detection) || !RC_HAS_OFF(detection_instrument) ||
      !RC_HAS_OFF(detection_note) || !RC_HAS_OFF(detection_note_bass))
    return -1;
  const uint64_t input = player < 2 ? 2 * (uint64_t)player : 2 * (uint64_t)player + 2;  // 0, 2, 6 and 8
  const char *detection = NULL;
  if (!player) {
    const char *service = RC_ADDR(detection_service) ? rc_mod_ptr((const void *)(uintptr_t)RC_GA(detection_service)) : NULL;
    const char *detector = service && RC_HAS_OFF(detection_service_detector) ? rc_mod_ptr(service + RC_OFF(detection_service_detector)) : NULL;
    detection = detector ? rc_mod_ptr(detector + RC_OFF(detector_detection)) : NULL;
  } else if (rs_player_game(player)) {  // (asked for without the player, the game may have no slot to look in)
    if (RC_ADDR(play_get_detection)) {
      detection = RC_HOST(OV_GUEST(play_get_detection, input));
    } else if (RC_ADDR(play_detect_input)) {
      const char *detector = RC_HOST(OV_GUEST(play_detect_input, input));
      detection = detector ? rc_mod_ptr(detector + RC_OFF(detector_detection)) : NULL;
    }
  }
  if (!detection) return -1;
  const int bass = RC_LD(uint32_t, detection + RC_OFF(detection_instrument)) == 2;
  const int note = RC_LD(int32_t, detection + (bass ? RC_OFF(detection_note_bass) : RC_OFF(detection_note))) & 0xff;
  return note < 128 ? note : 0;
}

int rc_players_playing(void) {
  int n = 0;
  for (int p = 0; p < RC_PLAYERS; p++) n += rs_player_game(p) != NULL;
  return n;
}

uint32_t rs_players_new(void) {
  static const char *game[RC_PLAYERS], *song[RC_PLAYERS];
  uint32_t which = 0;
  for (int p = 0; p < RC_PLAYERS; p++) {
    const char *g = rs_player_game(p), *s = rs_player_song(p);
    if (g != game[p] || s != song[p]) which |= 1u << p;
    game[p] = g, song[p] = s;
  }
  return which;
}
