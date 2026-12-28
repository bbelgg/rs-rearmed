// A song's chart out of the game's memory (song_chart.c), for game_state.c
#ifndef RS_SONG_CHART_H
#define RS_SONG_CHART_H

#include "rc_game.h"

// NOTE, a note in the game's chart, as rc_game.h has it. A chord's frets and name are its arrangement's, which only a chart
// kept since rs_chart_start has.
void rs_chart_note(const char *note, rc_note *out);
int rs_chart_start(void);  // from now on the charts are kept as they are loaded; 0, or -1
int rs_chart_frame(void);  // 1 when a chart was loaded since the last call

#endif
