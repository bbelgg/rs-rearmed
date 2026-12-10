// The iOS app is two halves: the shared app (rs_ios_app.m: the scene, the game's view, touch and keys, the key bar,
// iOS's keyboard, songs from outside the app, alerts, background and foreground) and an edition's face, which starts
// the edition's game and hands it the input (learn-play/lp_ios.m, mac/rsp_ios.m). Both editions take the Mac's key
// codes (Events.h), so the keys are mapped once, here. Main thread unless a function says otherwise.
#ifndef RS_IOS_H
#define RS_IOS_H

#import <UIKit/UIKit.h>
#include <stdint.h>

// --- the shared app's, for a face ------------------------------------------------------------------
extern UIView *rs_ios_view;                         // the game's view: the whole screen, under the key bar
void rs_ios_on_main(void (^b)(void));               // any thread: b on the main thread, waiting for it
void rs_ios_screen(CGSize *pts, CGFloat *backing);  // any thread: the game's part of the screen, in landscape
double rs_ios_game_scale(CGFloat backing, CGFloat pts_h);  // the game's pixels per point (RS_METAL_RETINA, _SCALE)
void rs_ios_follow_menus(void);                     // any thread, the game up: the key bar follows rs_ios_menu
void rs_ios_fail(const char *msg);                  // any thread: an alert, then quit; the caller waits for good
void rs_ios_present(UIViewController *vc);          // vc over what is up, once nothing is coming or going (an alert)

// --- the face's ----------------------------------------------------------------------------------
extern const char rs_ios_tag[];                   // the log lines' prefix ("lp")
extern const char rs_ios_name[];                  // the alerts' title ("RS Re-ARMed Learn & Play")
extern const struct rs_ios_key_def {              // the key bar's song search key: SHIFT (Learn & Play), / (Mac)
  const char *title;
  int mac;
  uint32_t ch;
} rs_ios_search;
int rs_ios_start(int argc, char **argv);          // a thread of the app's (8 MB stack): the game; nonzero: it failed
void rs_ios_view_loaded(UIView *v);               // rs_ios_view is made (the start comes later)
void rs_ios_layout(UIView *v);                    // rs_ios_view's layoutSubviews
void rs_ios_mouse(UIView *v, CGPoint p);          // the pointer to p, in v's points
void rs_ios_button(int button, int down);         // 0 left
void rs_ios_wheel(int steps);                     // + up (the list's top comes into view), - down
void rs_ios_key(int mac_code, int down, uint32_t ch);
void rs_ios_focus(int active);
void rs_ios_release_all(void);                    // every key and button up
void rs_ios_background(int on);                   // on: no frame is drawn until it is off again
int rs_ios_menu(char *out, int n);                // the game's thread: the game's current menu ("" if none)

#endif
