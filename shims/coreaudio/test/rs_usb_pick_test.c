// The choice of a USB input on iPhone and iPad (ios/compat/rs_usb_pick.h), step by step as the session's
// notifications come.
#include <stdlib.h>

#include "rs_usb_pick.h"

#define CHECK(x)                                              \
  do {                                                        \
    if (!(x)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
      exit(1);                                                \
    }                                                         \
  } while (0)

static rs_usb_pick p;
static int none(const char *offered, int again) { return rs_usb_pick_ask(&p, offered, RS_USB_ROUTE_NONE, NULL, again); }
static int mic(const char *offered, int again) { return rs_usb_pick_ask(&p, offered, RS_USB_ROUTE_OTHER, NULL, again); }
static int usb(const char *offered, const char *uid, int again) {
  return rs_usb_pick_ask(&p, offered, RS_USB_ROUTE_USB, uid, again);
}

int main(void) {
  // started without one, plugged in later: asked for once, and not again by the route changes asking brings
  CHECK(!mic(NULL, 1));
  CHECK(mic("cable", 0));
  CHECK(!mic("cable", 0));
  CHECK(!usb("cable", "cable", 0));
  // the app in the background (no input in the route) and back
  CHECK(!none("cable", 0));
  CHECK(!usb("cable", "cable", 1));
  // the player chooses the microphone: it stays, after the background too
  CHECK(!mic("cable", 0));
  CHECK(!mic("cable", 1));
  CHECK(!none("cable", 0));
  CHECK(!none("cable", 1));
  // unplugged and plugged in again
  CHECK(!mic(NULL, 0));
  CHECK(mic("cable", 0));
  // asked for in the background, where the route doesn't follow: once more in the foreground
  CHECK(!none("cable", 0));
  CHECK(mic("cable", 1));
  CHECK(!usb("cable", "cable", 0));
  // unplugged and plugged in again while the app slept, which nothing tells: no input in the foreground, then the
  // microphone if it was asked for too soon
  CHECK(!none("cable", 0));
  CHECK(none("cable", 1));
  CHECK(!mic("cable", 0));
  CHECK(mic("cable", 1));
  CHECK(!usb("cable", "cable", 0));
  // a second one beside the one in use changes nothing; it is asked for when the first is gone
  CHECK(!usb("interface", "cable", 1));
  CHECK(mic("interface", 0));
  CHECK(!usb("interface", "interface", 0));
  printf("ok\n");
  return 0;
}
