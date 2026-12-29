// The Android app is two halves, as the iOS app is (ios/app/rs_ios.h): the shared app (app/: SDL's activity with the
// key bar, the keyboard, the microphone's permission, the sound's devices, songs from outside, the life cycle) and an
// edition's face, which starts the edition's game and hands it the input. Both editions take the Mac's key codes
// (Events.h), so the keys are mapped once, here (linux/src/sdl_keys.c). SDL 3 has the window, as on Linux.
#ifndef RS_ANDROID_H
#define RS_ANDROID_H

#include <SDL3/SDL.h>
#include <signal.h>
#include <stdint.h>

// --- the shared app's, for a face ---------------------------------------------------------------------------------
// The app's folder, which is the Mac's RS Re-ARMed folder here (its private storage)
const char *rs_android_home(void);
int rs_android_deploy(
    const char *package,
    const char *word);  // rs_android_deploy.c: started with --deploy PACKAGE WORD, in the game's place
void rs_android_close(
    void);  // any thread: the activity ended, with the launcher there again (RsActivity.end), then the process
void rs_android_account(
    void);  // the saves' account, where nobody chose one: the settings and the copy's steam.env read
// The microphone's permission asked for and answered, the devices known: 1 allowed. Before the game starts.
int rs_android_ready(void);
void rs_android_init(void);  // SDL started, on its main thread: the touch screen and the life cycle
// SDL's main thread: an event looked at first; 1 when it was the app's (a finger, the back button, typed text)
int rs_android_event(const SDL_Event *e);
// The part of the screen the game has, in landscape, in the game's pixels: clear of the cut-outs at the sides (the
// same on both, so that the picture stays centred), 720 high (FULL: the screen's own pixels) at SCALE. Its shape is
// 16:9, with black beside it on a long phone, as the game stretches its menus to any other; RS_WINDOW_ANY_SHAPE=1: the
// screen's own
void rs_android_screen(int full, double scale, int *w, int *h);
int rs_android_side(void);  // what each side keeps clear for the cut-outs, in the window's pixels
int rs_android_wait_ms(void);  // how long SDL's main thread may wait for the next event: a late press is due
// The thread that shows the frames, before each swap. While the app is in the background it is held here, with the
// window's context let go (LET_GO), as Android takes the window's surface away; back, TAKE makes the context current on
// the window's new surface. 1 when it was held. (LET_GO NULL: it is SDL's main thread. SDL holds that one itself, in
// its events, and gives it the context back: TAKE comes after)
int rs_android_gate(void (*let_go)(void *), void (*take)(void *), void *u);
void rs_android_swap(SDL_Window *w);  // the same thread: the frame shown
void rs_android_lost(
    void);  // the driver has lost the context, and with it all the game drew with: the end, with a message
// These three on a thread's own stack, as Android's Java takes no call from another (the Mac game's code runs on one)
void rs_android_menu(const char *name);   // the game's current menu, now and then. What follows from it is below
void rs_android_playing(int on);          // any thread: a song is played, so the key bar goes
int rs_android_in_song(void);
// any thread: the menu's text field is at Y of the picture's height (0 to 1), which moves up for it to be seen above
// Android's keyboard. UP: the keyboard comes, as the game asks for the text, else it goes
void rs_android_typing(float y, int up);
void rs_android_fail(const char *msg);    // any thread: a message, then the end
// The network guard's filter, set or not: without it no game (rs_android_rules.h). 1 as it returns: the mods may load,
// as what the game starts with is what they need
int rs_android_guarded(int filter_set);

// --- rs_android_pace.c ---
void rs_android_pace_frame(int held);    // a frame is about to be shown (rs_android_gate's)
int rs_android_frame_ms(void);           // a frame's time of late
void rs_android_screen_rate(float hz);   // the screen's rate, whenever it changes
int rs_android_fps(void);   // the frames a second meant: RS_FPS, or 60
int rs_android_waits_now(
    void);  // low-latency presentation: does this frame wait for the graphics chip? (rs_android_wait.h)
void rs_android_pace_worked(int64_t ns);  // the time from the last swap's end to this swap
int rs_android_pace(
    void);  // the same to keep to by our own clock, or 0 where the screen runs at that (the game's thread)

// --- rs_android_hud.c: the stats on the screen, all on the thread that shows the frames but the last two ---
void rs_android_hud_frame(int held);     // a frame is about to be shown (rs_android_gate's)
void rs_android_hud_drawn(void);         // its drawing is done: before the swap, or before the context is let go
void rs_android_hud_begin(void);         // the next one's begins: after the swap
// Where the thread was off the processor, for the log: the drawing goes on in a target of W x H; the swap or the wait
// for the graphics chip has ended (and that wait's start)
void rs_android_hud_target(int w, int h);
void rs_android_hud_swapped(void);
void rs_android_hud_chip(int waits);
void rs_android_hud_where(const char *menu);  // the game's screen now, for the log's marks
void rs_android_hud_says(char *out, int n);   // for the log's minute
void rs_android_hud_show(
    const char *value);  // any thread, any stack: RS_HUD's new value, from the next frame on (rs_android_app.c)

// --- the log (rs_android_log.c) ---
void rs_android_log_start(void *jnienv);  // logs/last-run.log begun, the program's output in it from then on
int rs_android_log_join(const char *home);  // this process's output into the log there is
void rs_android_log_frame(int held);      // a frame is about to be shown (rs_android_gate's), for the minute's line
void rs_android_heat(char *out, int n);   // the phone's heat, in words
// A crash: REPORT writes the edition's lines (to descriptor 2: it runs in the signal's handler), then Android's handler
// has it, for its tombstone.
void rs_android_on_crash(void (*report)(int sig, siginfo_t *si, void *uc));

// --- the face's ---------------------------------------------------------------------------------------------------
extern const char rs_android_tag[];                                  // the log lines' prefix ("lp")
extern const int rs_android_takes_args;  // a release takes arguments too (the app without a game)
extern const char rs_android_search[];                               // the song search key: "SHIFT", "/"
void rs_android_edition_env(const char *home);                       // its environment, set before anything else runs
void rs_android_face_mouse(float x, float y);                        // in the window's pixels
void rs_android_face_button(int button, int down);
void rs_android_face_wheel(int steps);
void rs_android_face_key(int mac_code, int down, uint32_t ch);
void rs_android_face_background(int on);  // (keys up, focus gone) and back
#endif
