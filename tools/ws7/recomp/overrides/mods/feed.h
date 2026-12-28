// The companion feed (feed.c)
#ifndef RS_FEED_H
#define RS_FEED_H

#include <stddef.h>

#include "rc_game.h"

// Opens the feed when RS_FEED=1, in home; every app's main calls it before the game runs
void rs_feed_start(const char *home);
// The same whatever the switch says; 0, or -1 with a log line
int rs_feed_open(const char *home);
// An event as the feed's line, its newline included: the length, 0 when it doesn't fit
int rs_feed_line(const rc_game_event *e, char *out, size_t n);

#endif
