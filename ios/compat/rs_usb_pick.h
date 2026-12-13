// Which USB input the audio session is asked for (rs_hal_ios.m), apart from the session so the Mac's tests run it
// (shims/coreaudio/test/rs_usb_pick_test.c).
//
// A USB input offered (a cable or an interface) is asked for until the route has it. From then on the route is left
// alone until that input is unplugged: the player may have chosen another (iPadOS has a choice of microphone for each
// app), and asking changes the route itself, which must not ask again. One unplugged and plugged in again while the app
// slept looks as if it had never gone, but the route comes back with no input at all: then it is asked for again.
// Something unplugged can be anything, headphones too: the choice stays if neither that input nor the chosen one went.
#ifndef RS_USB_PICK_H
#define RS_USB_PICK_H

#include <stdio.h>
#include <string.h>

typedef struct {
  char asked[256];  // the input asked for, not yet in the route
  char had[256];    // the input the route has, or had when it went to another
  int left;         // the route went to another with that one still offered
} rs_usb_pick;

enum { RS_USB_ROUTE_NONE, RS_USB_ROUTE_OTHER, RS_USB_ROUTE_USB };  // the route's input: none, not a USB one, a USB one

// 1: ask for the input `offered`, the UID of the first USB input offered (NULL: none is). kind is the route's input,
// and uid its UID when it is a USB one. again: ask once more for one asked for before (the session is active again, the
// app is back in the foreground). All zero at the start, and again once an input is unplugged (rs_usb_pick_unplugged).
static inline int rs_usb_pick_ask(rs_usb_pick *p, const char *offered, int kind, const char *uid, int again) {
  if (!offered || kind == RS_USB_ROUTE_USB) {
    memset(p, 0, sizeof *p);
    if (kind == RS_USB_ROUTE_USB) snprintf(p->had, sizeof p->had, "%s", uid);
    return 0;
  }
  if (!strcmp(offered, p->had)) {
    if (kind == RS_USB_ROUTE_OTHER) p->left = 1;
    if (p->left || !again) return 0;
  } else if (!again && !strcmp(offered, p->asked)) {
    return 0;
  }
  memset(p, 0, sizeof *p);
  snprintf(p->asked, sizeof p->asked, "%s", offered);
  return 1;
}

// Something was unplugged. was, now: the UID of the route's input before it and after (NULL: none); offered: the UIDs of
// the n inputs offered now. What went can still be among them for a moment, so the route says first: the USB input also
// went if the route had it, and the chosen one if the route has another now.
static inline void rs_usb_pick_unplugged(rs_usb_pick *p, const char *was, const char *now, const char *const *offered,
                                         int n) {
  int had = 0, listed = 0;
  for (int i = 0; i < n; i++) {
    had |= !strcmp(offered[i], p->had);
    listed |= was && !strcmp(offered[i], was);
  }
  int chosen = !was || (now ? !strcmp(now, was) : listed);
  if (p->left && had && chosen && !(was && !strcmp(was, p->had))) return;
  memset(p, 0, sizeof *p);
}

#endif
