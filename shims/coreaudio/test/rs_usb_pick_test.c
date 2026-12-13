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
// unplugged, with the route's input before it and after, and up to three inputs offered now
static void gone(const char *was, const char *now, const char *a, const char *b, const char *c) {
  const char *offered[] = {a, b, c};
  rs_usb_pick_unplugged(&p, was, now, offered, c ? 3 : b ? 2 : 1);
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

  // the player chooses the microphone, then headphones are unplugged: it stays, in the background too
  CHECK(!usb("cable", "cable", 0));
  CHECK(!mic("cable", 0));
  gone("mic", "mic", "mic", "cable", NULL);
  CHECK(!mic("cable", 0) && !mic("cable", 1));
  gone("mic", NULL, "mic", "cable", NULL);
  gone(NULL, NULL, "mic", "cable", NULL);
  CHECK(!mic("cable", 0) && !none("cable", 1));
  // the chosen input itself goes, a headset's: the cable is asked for, with the headset's still offered too
  gone("headset", "mic", "mic", "cable", NULL);
  CHECK(mic("cable", 0));
  CHECK(!usb("cable", "cable", 0));
  CHECK(!mic("cable", 0));
  gone("headset", "mic", "mic", "cable", "headset");
  CHECK(mic("cable", 0));
  CHECK(!usb("cable", "cable", 0));
  // headphones unplugged with the cable in use change nothing
  gone("cable", "cable", "mic", "cable", NULL);
  CHECK(!usb("cable", "cable", 0));
  // the cable pulled, still offered as the route goes to the microphone, which is no choice: asked for when it is back
  CHECK(!mic("cable", 0));
  gone("cable", "mic", "mic", "cable", NULL);
  CHECK(mic("cable", 0));
  CHECK(!usb("cable", "cable", 0));
  // pulled while the microphone is chosen, and back before anything else is heard of it
  CHECK(!mic("cable", 0));
  gone("mic", "mic", "mic", NULL, NULL);
  CHECK(mic("cable", 0));
  CHECK(!usb("cable", "cable", 0));
  // pulled and plugged in again while the app slept, told after all, with the route on the microphone already
  CHECK(!none("cable", 0));
  gone("cable", "mic", "mic", "cable", NULL);
  CHECK(mic("cable", 0));
  printf("ok\n");
  return 0;
}
