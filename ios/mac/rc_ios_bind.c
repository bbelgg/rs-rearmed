// What the Mac game imports from libraries iOS doesn't have, and reaches: rc_image.c's resolve asks rc_ios_bind for a
// name before it looks the name up in the app and the system (iOS only). The image's other missing names are never
// reached on iOS (AppKit, CoreVideo, Gestalt: the shell's, which rsp_ios.m replaces) or are bound as on the Mac
// (libstdc++'s: shims/libstdcxx/gnu, linked into the app).
//
// The stand-ins: one display the size of the game's part of the screen, with one mode; a cursor that is never there;
// the window level a key asks for; no garbage collector; and the fatal-error alert of Carbon as the app's own.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CGGeometry.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rs_ios_screen(CGSize *pts, CGFloat *backing);  // ios/app/rs_ios.h (UIKit, which this C file doesn't include)
void rs_ios_fail(const char *msg);

// --- ApplicationServices (CoreGraphics' display API, macOS only) -----------------------------------
enum { DISPLAY = 1 };  // the one display's id
typedef struct {
  size_t w, h;
} mode;  // a CGDisplayModeRef
static mode g_mode;

static CGRect bounds(void) {
  CGSize s;
  CGFloat b;
  rs_ios_screen(&s, &b);
  g_mode.w = (size_t)(s.width * b);
  g_mode.h = (size_t)(s.height * b);
  return CGRectMake(0, 0, s.width, s.height);
}
static uint32_t main_display(void) { return DISPLAY; }
static CGRect display_bounds(uint32_t d) { return d == DISPLAY ? bounds() : CGRectZero; }
static int32_t active_displays(uint32_t max, uint32_t *ids, uint32_t *count) {
  if (ids && max) ids[0] = DISPLAY;
  if (count) *count = ids && !max ? 0 : 1;
  return 0;
}
// the mode is the screen's pixels, as P0 proposed; P5, where the game first runs, shows what it makes of it
static CFArrayRef all_modes(uint32_t d, CFDictionaryRef options) {
  (void)options;
  if (d != DISPLAY) return NULL;
  bounds();
  const void *m = &g_mode;
  return CFArrayCreate(NULL, &m, 1, NULL);  // not CF objects: the array doesn't retain them, as nothing releases them
}
static size_t mode_width(const mode *m) { return m ? m->w : 0; }
static size_t mode_height(const mode *m) { return m ? m->h : 0; }
static CFStringRef mode_encoding(const mode *m) {
  (void)m;
  return CFStringCreateWithCString(NULL, "PPPPPPPPRRRRRRRRGGGGGGGGBBBBBBBB", kCFStringEncodingASCII);  // 32 bits
}
static uint32_t gl_display_mask(uint32_t d) { return d == DISPLAY ? 1 : 0; }
static int32_t cursor(uint32_t d) {  // CGDisplayHideCursor, CGDisplayShowCursor: a touch screen has none
  (void)d;
  return 0;
}
static int32_t window_level(int32_t key) {  // one window, the game's: nothing is above or below it
  (void)key;
  return 0;
}

// --- libobjc ------------------------------------------------------------------------------------
static signed char collecting(void) { return 0; }  // objc_collectingEnabled: never on iOS

// --- Carbon: the game's fatal-error alert -------------------------------------------------------
static int32_t create_alert(int16_t type, CFStringRef error, CFStringRef explanation, const void *param, void **out) {
  (void)type;
  (void)param;
  char a[512] = "", b[1024] = "";
  if (error) CFStringGetCString(error, a, sizeof a, kCFStringEncodingUTF8);
  if (explanation) CFStringGetCString(explanation, b, sizeof b, kCFStringEncodingUTF8);
  size_t n = strlen(a) + strlen(b) + 3;
  char *t = malloc(n);
  if (!t) return -108;  // memFullErr
  snprintf(t, n, *b ? "%s\n\n%s" : "%s", a, b);
  if (out) *out = t;
  return 0;
}
static int32_t run_alert(void *alert, void *filter, int16_t *hit) {  // the app's alert, then the app quits
  (void)filter;
  (void)hit;
  fprintf(stderr, "[rc] the game's alert: %s\n", alert ? (const char *)alert : "");
  rs_ios_fail(alert ? (const char *)alert : "The game stopped.");
  return 0;
}

static const struct {
  const char *name;
  void *fn;
} stand_ins[] = {
    {"CGMainDisplayID", (void *)main_display},
    {"CGDisplayBounds", (void *)display_bounds},
    {"CGGetActiveDisplayList", (void *)active_displays},
    {"CGDisplayCopyAllDisplayModes", (void *)all_modes},
    {"CGDisplayModeGetWidth", (void *)mode_width},
    {"CGDisplayModeGetHeight", (void *)mode_height},
    {"CGDisplayModeCopyPixelEncoding", (void *)mode_encoding},
    {"CGDisplayIDToOpenGLDisplayMask", (void *)gl_display_mask},
    {"CGDisplayHideCursor", (void *)cursor},
    {"CGDisplayShowCursor", (void *)cursor},
    {"CGWindowLevelForKey", (void *)window_level},
    {"objc_collectingEnabled", (void *)collecting},
    {"CreateStandardAlert", (void *)create_alert},
    {"RunStandardAlert", (void *)run_alert},
};

// name: without the leading underscore. NULL: not one of these.
void *rc_ios_bind(const char *name) {
  for (size_t i = 0; i < sizeof stand_ins / sizeof *stand_ins; i++)
    if (!strcmp(name, stand_ins[i].name)) return stand_ins[i].fn;
  return NULL;
}
