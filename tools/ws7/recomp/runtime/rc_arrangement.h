// A song's arrangements: which there are, who plays which, a mod's choice of one for a player, and a mod's own variants.
//
//   static void on_page(void *user) {                       // player 1 gets the rhythm arrangement of every song that has one
//     rc_arrangement a = {.size = sizeof a};
//     for (int k = 0; k < rc_arrangements(); k++)
//       if (!rc_arrangement_get(k, &a) && a.kind == RC_ARRANGEMENT_RHYTHM) { rc_arrangement_choose(0, a.id); break; }
//   }
//   __attribute__((constructor)) static void init(void) { rc_arrangement_on_page(on_page, NULL); }
//
// Players count from 0. Players 2 and 3 are answered for while the app has them: not with that feature off, nor when a mod
// does it (rc_feature.h). An arrangement is known by its id, the game's PersistentID as text, as rc_chart.id has it.
// Everything but the variants is for the game's thread (an event, or a hook).
#ifndef RC_ARRANGEMENT_H
#define RC_ARRANGEMENT_H

#include <stdint.h>

#include "rc_chart.h"

enum { RC_ARRANGEMENT_OTHER, RC_ARRANGEMENT_LEAD, RC_ARRANGEMENT_RHYTHM, RC_ARRANGEMENT_BASS, RC_ARRANGEMENT_COMBO };

typedef struct rc_arrangement {
  uint32_t size;   // set by the caller to sizeof(rc_arrangement); what the app knows of it is filled in
  int32_t kind;    // RC_ARRANGEMENT_
  char id[36];
  char path[28];   // the kind as the game has it: "Lead"
  char name[64];   // as the song's page has it, in the player's language, with a number when two have one name: "Lead 2"
} rc_arrangement;

// --- a song's arrangements ------------------------------------------------------------------------------------------
// They are those of the song whose page (Learn a Song, or Play a Song of Multiplayer) was opened last, from then until
// another's is. A song that is played without that page (Nonstop Play, the Guitarcade) has none here.

// In a mod's constructor, once, for all of this but the variants: 0, or -1 with a log line
int rc_arrangement_follow(void);
int rc_arrangements(void);                          // how many, 0 for none
int rc_arrangement_get(int at, rc_arrangement *out); // the one at a place, from 0: 0, or -1
// The place of a player's: the one chosen while the page is open, and then the one they play. -1 for none, or not known.
// The game has a choice for player 1 on that page with one player too
int rc_arrangement_of(int player);

// fn is called as a song's page is opened, when the game has chosen for each player and has shown nothing yet: the place to
// choose from. The constructor's rc_arrangement_follow is made with it. Not on the way back from the page's own lists, nor
// after the song. 0, or -1 with a log line
typedef void (*rc_arrangement_fn)(void *user);
int rc_arrangement_on_page(rc_arrangement_fn fn, void *user);

// Chooses the arrangement of that id for a player, while the song's page is open: the song is played with it. 0, or -1 with
// a log line: no page is open (one of its lists over it, or a song that has started), it isn't the song's, or it is a bass's
// and the player is on a guitar (or the other way round), by their PATH. One the game keeps locked can be chosen, but the
// game then says at PLAY that it is locked, as when the player chooses it.
// Outside rc_arrangement_on_page the page shows it only when it is next drawn anew. The player can still choose another. For
// players 0 and 1 it is for this visit to the page; for 2 and 3 the app keeps a choice for the run, as when they make it
int rc_arrangement_choose(int player, const char *id);

// --- variants -------------------------------------------------------------------------------------------------------
// A variant is an arrangement with an edit of its chart (rc_chart.h), under a name: "No chords". A mod offers it, and one
// is put in the arrangement's place by a call. What it changes the player sees and is judged by.
//
//   static int simple(rc_chart *c, void *user) { return rc_chart_drop_chords(c) > 0; }
//   rc_arrangement_offer(NULL, "No chords", simple, NULL);           in the constructor
//   rc_arrangement_choose_variant(a.id, "No chords");                before the song is started
//
// The game's own song page doesn't show the variants: a mod shows them itself.
//
// What to know of it:
//   - it is there when the arrangement's chart is loaded, which is as a song starts. A restart doesn't load it again, nor
//     does a choice made during the song: the song has to be left and started anew;
//   - two players on one arrangement share one chart, so both have the variant. Two on one song with a different variant each
//     need two arrangements;
//   - a song with one is an altered one (rc_play.h), when the edit changed something;
//   - the edit runs before every edit of rc_chart_on_load that has order 0 or more, and by its rules, on the thread that loads.
// These calls may come from any thread.

// Offers a variant of the arrangement of that id, or with NULL of every one. The first offer of all is made in a mod's
// constructor; others may come later. A name that is offered for the same id already is that offer's, changed. 0, or -1 with a
// log line
int rc_arrangement_offer(const char *id, const char *name, rc_chart_fn fn, void *user);
// The names offered for an arrangement: how many, and the one at a place from 0 (NULL past the last)
int rc_arrangement_variants(const char *id);
const char *rc_arrangement_variant(const char *id, int at);
// The variant the arrangement is loaded with from now on, for the run; NULL: none, as it is in the song. 0, or -1 with a log
// line (none of that name is offered for it)
int rc_arrangement_choose_variant(const char *id, const char *name);
const char *rc_arrangement_variant_of(const char *id);  // the one chosen, NULL for none

#endif
