// A chart file's body (an inflated SNG) to the chart a mod is given (rc_chart.h) and back (chart_sng.c)
#ifndef RS_CHART_SNG_H
#define RS_CHART_SNG_H

#include "rc_chart.h"

rc_chart *rs_sng_read(const uint8_t *body, size_t size);  // NULL: not a body this reads, or no memory
void rs_sng_free(rc_chart *c);
uint8_t *rs_sng_write(const rc_chart *c, size_t *size);   // malloc'ed; NULL: no memory, or over 64 MB
size_t rs_sng_length(const rc_chart *c);                  // of that, the chart without what follows it
// What the game couldn't take, in `why`: -1; else 0. `was`: the chart before the edit
int rs_sng_check(const rc_chart *c, const rc_chart *was, char *why, size_t n);
// Puts right what follows from the rest, in a chart that passed the check. Levels that are as `was` has them stay
// byte for byte; NULL: all are made anew. 0, or -1 (no memory)
int rs_sng_rebuild(rc_chart *c, const rc_chart *was);

#endif
