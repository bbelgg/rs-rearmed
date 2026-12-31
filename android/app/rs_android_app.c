// The Android app's native half that both editions share (rs_android.h): what RsActivity.java calls, the touch screen,
// the back button, the on-screen keyboard's text, and the app going to the background and back.
#include "rs_android.h"

#include <dirent.h>
#include <jni.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>

#include "rs_android_rules.h"
#include "rs_android_touch.h"
#include "rs_android_typing.h"
#include "rs_audio_aaudio.h"

#define LOG(fmt, ...) fprintf(stderr, "%s: " fmt, rs_android_tag, ##__VA_ARGS__)
#define JNI(ret, name) JNIEXPORT ret JNICALL Java_io_github_bbelgg_rsrearmed_RsActivity_##name

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond = PTHREAD_COND_INITIALIZER;

// --- what Java tells, on its own thread ----------------------------------------------------------------------------
static char g_home[512];
static int g_mic = -1;  // -1: not answered yet
static float g_density = 1;

const char *rs_android_home(void) { return g_home; }

static int g_screen[3] = {1280, 720, 0};  // the screen in landscape, and the widest cut-out at its sides
void rs_android_screen(int full, double scale, int *w, int *h) {
  double sw = g_screen[0] - 2 * g_screen[2], sh = g_screen[1];
  const char *any = getenv("RS_WINDOW_ANY_SHAPE");
  if (!any || strcmp(any, "1")) {  // the largest 16:9 there
    if (sw * 9 > sh * 16) sw = sh * 16 / 9;
    else sh = sw * 9 / 16;
  }
  double k = (full || sh <= 720 ? 1.0 : 720.0 / sh) * scale;
  *w = (int)(sw * k + 0.5) & ~1;
  *h = (int)(sh * k + 0.5) & ~1;
}
int rs_android_side(void) { return g_screen[2]; }

// (1: the start takes arguments)
JNI(jboolean, nativeStart)(JNIEnv *env, jclass c, jstring home, jfloat density, jint width, jint height, jint side) {
  (void)c;
  const char *h = (*env)->GetStringUTFChars(env, home, NULL);
  snprintf(g_home, sizeof g_home, "%s", h);
  (*env)->ReleaseStringUTFChars(env, home, h);
  g_density = density;
  g_screen[0] = width, g_screen[1] = height, g_screen[2] = side;
  // where the editions look for their folder, and for what else a desktop's session gives
  setenv("RS_NATIVE_HOME", g_home, 1), setenv("LP_HOME", g_home, 1), setenv("HOME", g_home, 1);
  char tmp[600];
  snprintf(tmp, sizeof tmp, "%s/../cache", g_home);
  setenv("TMPDIR", tmp, 1);
  static int once;
  if (!once++) rs_android_log_start(env), rs_android_rules_switches(g_home), rs_android_edition_env(g_home);
  return rs_android_test_build || rs_android_takes_args;
}

// RS_STEAM_ID is the account the copy of the game files names. Where that one has no saves on this device and exactly
// one other has, it is that one: no Steam brings the first one's here, and the game would list no profile.
void rs_android_account(void) {
  const unsigned long long first = 76561197960265728ULL;  // (a SteamID64 less this is the number of its folder)
  const char *id = getenv("RS_STEAM_ID"), *data = getenv("RS_STEAM_DATA_DIR");
  DIR *d = data ? opendir(data) : NULL;
  unsigned long long named = id ? strtoull(id, NULL, 10) : 0, only = 0;
  if (named > first) named -= first;
  int n = 0, its = 0;
  for (struct dirent *e; d && (e = readdir(d));) {
    char p[1200], *end;
    struct stat s;
    unsigned long long a = strtoull(e->d_name, &end, 10);
    if (!a || *end || snprintf(p, sizeof p, "%s/%s/221680", data, e->d_name) >= (int)sizeof p || stat(p, &s) ||
        !S_ISDIR(s.st_mode))
      continue;
    only = a, n++, its |= a == named;
  }
  if (d) closedir(d);
  if (n != 1 || its) return;
  char set[32];
  snprintf(set, sizeof set, "%llu", first + only);
  setenv("RS_STEAM_ID", set, 1);
  if (named) LOG("the saves on this device are another Steam account's than the game files name: theirs is used\n");
}

int rs_android_guarded(int filter_set) {
  char cpu[PROP_VALUE_MAX] = "";
  __system_property_get("ro.product.cpu.abi", cpu);
  if (!rs_android_rules_start(filter_set, cpu))
    rs_android_fail("The network guard can't be set up on this device, so the game does not start.");
  return 1;
}

// The activity is gone for good: swiped away from the recent apps, or closed by Android; or Android makes it anew, for
// a change that the manifest doesn't name (FINISHING 0). The game can't be started twice in one process, so this one
// ends with it. (Its saves are written as they are made.)
JNI(void, nativeEnd)(JNIEnv *env, jclass c, jboolean finishing) {
  (void)env, (void)c;
  LOG("%s\n", finishing ? "the app was closed" : "Android made the app's screen anew, which ends the game");
  _exit(0);
}

JNI(void, nativeScreenRate)(JNIEnv *env, jclass c, jfloat hz) {
  (void)env, (void)c;
  rs_android_screen_rate(hz);
}

JNI(void, nativeMicrophone)(JNIEnv *env, jclass c, jboolean allowed) {
  (void)env, (void)c;
  LOG("microphone %s\n", allowed ? "allowed" : "not allowed: no guitar input");
  rs_aaudio_microphone(allowed);
  pthread_mutex_lock(&g_lock);
  g_mic = allowed;
  pthread_cond_broadcast(&g_cond);
  pthread_mutex_unlock(&g_lock);
}

// The devices as arrays: six numbers each (id, type, input, channels, vendor, product), and two strings (name, address)
JNI(void, nativeAudioDevices)(JNIEnv *env, jclass c, jintArray numbers, jobjectArray strings) {
  (void)c;
  int n = (*env)->GetArrayLength(env, numbers) / 6;
  jint *v = (*env)->GetIntArrayElements(env, numbers, NULL);
  rs_aaudio_device *d = calloc((size_t)n + 1, sizeof *d);
  for (int i = 0; d && i < n; i++) {
    d[i].id = v[6 * i], d[i].type = v[6 * i + 1], d[i].is_input = v[6 * i + 2], d[i].channels = v[6 * i + 3];
    d[i].vendor = (unsigned)v[6 * i + 4], d[i].product = (unsigned)v[6 * i + 5];
    for (int k = 0; k < 2; k++) {
      jstring s = (*env)->GetObjectArrayElement(env, strings, 2 * i + k);
      const char *t = s ? (*env)->GetStringUTFChars(env, s, NULL) : NULL;
      if (t) snprintf(k ? d[i].address : d[i].name, k ? sizeof d[i].address : sizeof d[i].name, "%s", t);
      if (t) (*env)->ReleaseStringUTFChars(env, s, t);
      if (s) (*env)->DeleteLocalRef(env, s);
    }
    int usb = d[i].vendor || d[i].product;  // (only then its name: a Bluetooth headset's is often its owner's)
    LOG("sound device %d: %s, type %d, %d channels, %s %04x:%04x\n", d[i].id, d[i].is_input ? "input" : "output",
        d[i].type, d[i].channels, usb ? d[i].name : "not USB", d[i].vendor, d[i].product);
  }
  if (d) rs_aaudio_devices(d, n);
  free(d);
  (*env)->ReleaseIntArrayElements(env, numbers, v, JNI_ABORT);
}

int rs_android_ready(void) {
  pthread_mutex_lock(&g_lock);
  while (g_mic < 0) pthread_cond_wait(&g_cond, &g_lock);
  int m = g_mic;
  pthread_mutex_unlock(&g_lock);
  return m;
}

// --- the key bar and the keyboard: Java's thread, and what they do on SDL's main thread
// --------------------------------
static int g_press_ms = 50;  // a press's length at least: three of the game's frames (rs_touch_frame)
typedef struct { int mac, down; uint32_t ch; } key_ask;
static struct { int mac, up; int64_t least; } g_keys[8];  // the ones down, and until when; UP: let go already
static void key_main(void *p) {
  key_ask k = *(key_ask *)p;
  free(p);
  int i = 0, n = (int)(sizeof g_keys / sizeof *g_keys);
  while (i < n && !(g_keys[i].least && g_keys[i].mac == k.mac)) i++;
  if (!k.down) {
    if (i < n) g_keys[i].up = 1;  // (key_tick's)
    return;
  }
  if (i == n)
    for (i = 0; i < n && g_keys[i].least; i++) {}
  if (i == n) return;
  g_keys[i].mac = k.mac, g_keys[i].up = 0, g_keys[i].least = (int64_t)SDL_GetTicks() + g_press_ms;
  rs_android_face_key(k.mac, 1, k.ch);
}
static void key_tick(int64_t ms) {
  for (size_t i = 0; i < sizeof g_keys / sizeof *g_keys; i++)
    if (g_keys[i].least && g_keys[i].up && ms >= g_keys[i].least)
      g_keys[i].least = 0, rs_android_face_key(g_keys[i].mac, 0, 0);
}
JNI(void, nativeKey)(JNIEnv *env, jclass c, jint mac, jboolean down, jint ch) {
  (void)env, (void)c;
  key_ask *k = malloc(sizeof *k);
  if (!k) return;
  *k = (key_ask){mac, down, down ? (uint32_t)ch : 0};
  if (!SDL_RunOnMainThread(key_main, k, false)) free(k);
}
enum { KEYBOARD_UP = 1, KEYBOARD_AWAY = 2, KEYBOARD_OTHER = 3 };
static void keyboard_main(void *p) {
  int n = 0, ask = (int)(intptr_t)p;
  SDL_Window **w = SDL_GetWindows(&n);
  if (w && n) {
    int up = SDL_TextInputActive(w[0]);
    if (ask == KEYBOARD_OTHER) ask = up ? KEYBOARD_AWAY : KEYBOARD_UP;
    if (ask == KEYBOARD_AWAY && up) SDL_StopTextInput(w[0]);
    if (ask == KEYBOARD_UP) {  // plain characters, each as it is typed: no suggestions, no corrections, no capital made
                               // of the first
      SDL_PropertiesID p = SDL_CreateProperties();
      SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER,
                            0x1 | 0x90 | 0x80000);  // text, a visible password's, no suggestions
      SDL_StartTextInputWithProperties(w[0], p);
      SDL_DestroyProperties(p);
    }
  }
  SDL_free(w);
}
JNI(void, nativeKeyboard)(JNIEnv *env, jclass c) {
  (void)env, (void)c;
  SDL_RunOnMainThread(keyboard_main, (void *)KEYBOARD_OTHER, false);
}

#ifdef RS_ANDROID_TEST
// Android's Java takes no call from another stack than the thread's own (it throws a StackOverflowError in its place),
// and the Mac game's code runs on one of the seam's (rcapp_on_big_stack). The emulator's translation hides that: here
// it ends a build for tests.
static void own_stack(const char *name) {
  pthread_attr_t a;
  void *lo = NULL;
  size_t n = 0;
  if (pthread_getattr_np(pthread_self(), &a) || pthread_attr_getstack(&a, &lo, &n)) return;
  const char *at = __builtin_frame_address(0);
  if (at >= (char *)lo && at < (char *)lo + n) return;
  LOG("%s() is called from a stack that isn't the thread's own: a phone refuses that\n", name);
  abort();
}
#else
#define own_stack(name) ((void)0)
#endif
// The activity's own methods, from any thread, on its own stack
static jobject activity_call(JNIEnv **envp, const char *name, const char *sig, jmethodID *m) {
  own_stack(name);
  JNIEnv *env = *envp = SDL_GetAndroidJNIEnv();
  jobject a = env ? SDL_GetAndroidActivity() : NULL;
  if (!a) return NULL;
  jclass cl = (*env)->GetObjectClass(env, a);
  *m = (*env)->GetMethodID(env, cl, name, sig);
  (*env)->DeleteLocalRef(env, cl);
  return a;
}
static void bar_flip(void *u) {
  (void)u;
  JNIEnv *env;
  jmethodID m;
  jobject a = activity_call(&env, "flipBar", "()V", &m);
  if (a) (*env)->CallVoidMethod(env, a, m), (*env)->DeleteLocalRef(env, a);
}
static _Atomic int g_stats = -1;  // RS_HUD's new value, until the next frame tells the activity
void rs_android_hud_show(const char *value) { atomic_store(&g_stats, *value ? atoi(value) : 2); }
static void stats_tell(void) {
  if (atomic_load_explicit(&g_stats, memory_order_relaxed) < 0) return;
  int level = atomic_exchange(&g_stats, -1);
  JNIEnv *env;
  jmethodID m;
  jobject a = activity_call(&env, "stats", "(I)V", &m);
  if (a) (*env)->CallVoidMethod(env, a, m, (jint)level), (*env)->DeleteLocalRef(env, a);
}
static _Atomic int g_playing;  // a song is played
int rs_android_in_song(void) { return atomic_load_explicit(&g_playing, memory_order_relaxed); }
void rs_android_playing(int on) {
  atomic_store(&g_playing, on);
  JNIEnv *env;
  jmethodID m;
  jobject a = activity_call(&env, "playing", "(Z)V", &m);
  if (a) (*env)->CallVoidMethod(env, a, m, (jboolean)(on != 0)), (*env)->DeleteLocalRef(env, a);
}

void rs_android_typing(float y, int up) {
  JNIEnv *env;
  jmethodID m;
  jobject a = activity_call(&env, "typing", "(F)V", &m);  // (0: as it was)
  if (a) (*env)->CallVoidMethod(env, a, m, (jfloat)y), (*env)->DeleteLocalRef(env, a);
  SDL_RunOnMainThread(keyboard_main, (void *)(intptr_t)(up ? KEYBOARD_UP : KEYBOARD_AWAY), false);
}

void rs_android_close(void) {
  JNIEnv *env;
  jmethodID m;
  jobject a = activity_call(&env, "close", "()V", &m);
  if (a) (*env)->CallVoidMethod(env, a, m), (*env)->DeleteLocalRef(env, a);
  sleep(3);  // (nativeEnd ends it before)
  _exit(0);
}

static _Atomic int g_any_tap;
static _Atomic int g_field;  // a dialog asks for a text

static int playing_menu(const char *m) {  // (rs_ios_app.m's)
  size_t n = strlen(m);
  return n > 5 && !strcmp(m + n - 5, "_Game");
}
void rs_android_menu(const char *m) {
  static char seen[64];
  if (!strcmp(m, seen)) return;
  snprintf(seen, sizeof seen, "%s", m);
  rs_android_hud_where(m);
  LOG("menu: %s%s\n", m, playing_menu(m) ? " (the key bar hides)" : "");
  rs_android_playing(playing_menu(m));
  atomic_store(&g_any_tap, !strcmp(m, "TitleScreen"));  // (only its "Begin" takes a click)
  static int asked;
  int ask = !strcmp(m, "TextEntryDialog"), songs = strstr(m, "_Songs") != NULL;  // (a dialog's field, and the search's)
  atomic_store(&g_field, ask);
  if (ask || asked || songs) rs_android_typing(songs ? 0.32f : 0.48f, ask);
  asked = ask;
}

void rs_android_fail(const char *msg) {
  LOG("%s\n", msg);
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "RS Re-ARMed", msg, NULL);
  _exit(1);
}

// --- text typed on Android's keyboard: each character's key on a Mac's (US layout) with that character, one at a time,
// as a typist's are (the iOS app's char_key and type_next)
static int char_key(uint32_t c) {
  static const char rows[] = "asdfhgzxcv\0bqweryt123465=97-80]ou[ip\0lj'k;\\,/nm.\0\0`";
  static const char shifted[] = "!@#$%^&*()_+{}|:\"<>?~", plain[] = "1234567890-=[]\\;',./`";
  if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  const char *s = c && c < 0x80 ? strchr(shifted, (int)c) : NULL;
  if (s) c = (uint32_t)(unsigned char)plain[s - shifted];
  if (c == ' ') return 0x31;
  for (int i = 0; i < 51; i++)
    if (rows[i] && (uint32_t)(unsigned char)rows[i] == c) return i;
  return -1;
}
#define TYPED 1024
static struct { int mac, down; uint32_t ch; } g_typed[TYPED];
static unsigned g_typed_w, g_typed_r;
static int64_t g_typed_at;
static void type_step(int mac, int down, uint32_t ch) {
  g_typed[g_typed_w % TYPED].mac = mac, g_typed[g_typed_w % TYPED].down = down, g_typed[g_typed_w++ % TYPED].ch = ch;
}
// In a dialog's field a character that has Shift on the keyboard gets it, as Learn & Play goes by that key. Not in the
// song search, whose own key it is there, and which takes no notice of capitals.
static void type_key(int mac, uint32_t ch) {
  int shift = atomic_load(&g_field) && rs_typing_shifted(ch);
  if (g_typed_w - g_typed_r > TYPED - 4) return;
  if (shift) type_step(0x38, 1, 0);
  type_step(mac, 1, ch), type_step(mac, 0, 0);
  if (shift) type_step(0x38, 0, 0);
}
static int64_t type_tick(int64_t ms) {  // ms until the next, or -1
  if (g_typed_w == g_typed_r) return -1;
  if (ms < g_typed_at) return g_typed_at - ms;
  unsigned i = g_typed_r++ % TYPED;
  rs_android_face_key(g_typed[i].mac, g_typed[i].down, g_typed[i].ch);
  g_typed_at = ms + g_press_ms;
  return g_press_ms;
}

// --- SDL's events ----------------------------------------------------------------------------------------------------
static void t_move(void *u, float x, float y) { (void)u, rs_android_face_mouse(x, y); }
static void t_button(void *u, int down) {
  static int enter;
  (void)u;
  if (down) enter = atomic_load(&g_any_tap);
  if (enter) rs_android_face_key(0x24, down, down ? '\r' : 0);
  else rs_android_face_button(0, down);
}
// The game's lists go one row a frame, whatever the wheel did in it: its steps one a frame
static int g_steps;
static int64_t g_step_at;
static void t_wheel(void *u, int steps) {
  (void)u;
  if ((g_steps < 0) != (steps < 0)) g_steps = 0;
  if (abs(g_steps) < 40) g_steps += steps;
}
static void wheel_tick(int64_t ms) {
  if (!g_steps || ms < g_step_at) return;
  int one = g_steps < 0 ? -1 : 1;
  g_steps -= one, g_step_at = ms + rs_android_frame_ms();
  rs_android_face_wheel(one);
}
static int64_t g_escape_up = -1;
static void t_escape(void *u) {
  (void)u;
  rs_android_face_key(0x35, 1, 27);
  g_escape_up = (int64_t)SDL_GetTicks() + g_press_ms;
}

// The sound given to another app (a call, an alarm): the song waits in its pause menu. While it is the other app's for
// a time only, the game's streams are closed, the microphone's too, and open again when it comes back.
static int g_silent;
static void focus_main(void *p) {
  int is = (int)(intptr_t)p;  // 1 had again, 0 lost for a time, -1 lost for good
  LOG("the sound is %s\n", is > 0 ? "ours" : is ? "another app's" : "another app's for now");
  if (is <= 0 && atomic_load(&g_playing)) t_escape(NULL);
  if (g_silent == (is == 0)) return;
  g_silent = is == 0;
  rs_aaudio_background(g_silent);
}
JNI(void, nativeSound)(JNIEnv *env, jclass c, jint is) {
  (void)env, (void)c;
  SDL_RunOnMainThread(focus_main, (void *)(intptr_t)is, false);
}

int rs_android_wait_ms(void) {
  g_press_ms = rs_touch_frame(rs_android_frame_ms());
  int64_t ms = (int64_t)SDL_GetTicks(), a = rs_touch_tick(ms), b = type_tick(ms);
  key_tick(ms), wheel_tick(ms);
  if (g_escape_up >= 0 && ms >= g_escape_up) g_escape_up = -1, rs_android_face_key(0x35, 0, 0);
  int64_t due = g_escape_up >= 0 ? g_escape_up - ms : 100;
  if (a >= 0 && a < due) due = a;
  if (b >= 0 && b < due) due = b;
  return due > 0 ? (int)due : 1;
}

int rs_android_event(const SDL_Event *e) {
  int w = 0, h = 0;
  int64_t ms = (int64_t)SDL_GetTicks();
  switch (e->type) {
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
      SDL_GetWindowSizeInPixels(SDL_GetWindowFromID(e->tfinger.windowID), &w, &h);
      (e->type == SDL_EVENT_FINGER_DOWN ? rs_touch_down : e->type == SDL_EVENT_FINGER_UP ? rs_touch_up : rs_touch_move)(
          (int64_t)e->tfinger.fingerID, e->tfinger.x * (float)w, e->tfinger.y * (float)h, ms);
      return 1;
    case SDL_EVENT_FINGER_CANCELED: rs_touch_cancel(); return 1;
    case SDL_EVENT_MOUSE_MOTION: return e->motion.which == SDL_TOUCH_MOUSEID;  // (SDL's own mouse of a finger: ours is)
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: return e->button.which == SDL_TOUCH_MOUSEID;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
      // SDL makes keys of the on-screen keyboard's characters itself (no keyboard's: 0), down and up in the same
      // moment, which a game that looks at its keys once a frame can miss: ours, held for some frames, come from the
      // text below, and Backspace, which has no text, from here. A real keyboard's letters come both ways too while a
      // text is typed (rs_android_typing.h). Return puts the keyboard away.
      if (e->key.scancode == SDL_SCANCODE_RETURN && e->type == SDL_EVENT_KEY_UP)
        SDL_StopTextInput(SDL_GetWindowFromID(e->key.windowID));
      static uint8_t dropped[SDL_SCANCODE_COUNT];  // (their releases go too: one would cut the typed key's press short)
      if (e->type == SDL_EVENT_KEY_DOWN) {
        int what = rs_typing_key(e->key.which, e->key.scancode, e->key.key, e->key.mod,
                                 SDL_TextInputActive(SDL_GetWindowFromID(e->key.windowID)), atomic_load(&g_field));
        if (what == RS_TYPING_BACKSPACE) type_key(0x33, 8);
        if (e->key.which != RS_OUR_KEYBOARD) dropped[e->key.scancode] = what != RS_TYPING_GAME;
      }
      if (e->key.which != RS_OUR_KEYBOARD && dropped[e->key.scancode]) return 1;
      if (e->key.scancode != SDL_SCANCODE_AC_BACK) return 0;
      if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) rs_android_face_key(0x35, 1, 27);  // the back button: Escape
      if (e->type == SDL_EVENT_KEY_UP) rs_android_face_key(0x35, 0, 0);
      return 1;
    case SDL_EVENT_TEXT_INPUT:
      for (const char *p = e->text.text; p && *p;) {
        uint32_t c = SDL_StepUTF8(&p, NULL);
        int k = c == '\n' ? 0x24 : char_key(c);
        if (k >= 0) type_key(k, c == '\n' ? '\r' : c);
      }
      return 1;
    default: return 0;
  }
}

// --- the background
// ----------------------------------------------------------------------------------------------------
static int g_back;       // (g_lock) in the background
static int g_presents;   // a thread shows frames
static int g_held;       // and is held
static pthread_t g_shower;  // that thread: SDL's main thread, where one does both (linux/src/shell.c)
static int
    g_fresh;  // (its own) that one was in the background: SDL held it, in its events, and gave it the context back
static int g_was_playing;  // (SDL's main thread) a song was played when it went there
static _Atomic int g_asked;

// A frame is about to be shown. HELD: the app was in the background. AGAIN: the time since the last one is no frame's
static void frame(int held, int again) {
  rs_android_pace_frame(again), rs_android_log_frame(held), rs_android_hud_frame(again);
  stats_tell();
}
int rs_android_gate(void (*let_go)(void *), void (*take)(void *), void *u) {
  if (!let_go) {
    if (!g_presents) g_shower = pthread_self(), g_presents = 1;
    while (g_back) SDL_PumpEvents();  // (it comes back once before it holds this thread, with no context)
    int fresh = g_fresh;
    g_fresh = 0;
    if (fresh) take(u);
    frame(fresh, fresh);
    return fresh;
  }
  if (!atomic_load_explicit(&g_asked, memory_order_relaxed)) {
    g_presents = 1;
    frame(0, 0);
    return 0;
  }
  pthread_mutex_lock(&g_lock);
  g_presents = 1;
  int held = g_back;
#ifdef RS_ANDROID_TEST
  SDL_GLContext ctx = SDL_GL_GetCurrentContext();
#endif
  if (held) {
    rs_android_hud_drawn();
    let_go(u);
    g_held = 1;
    pthread_cond_broadcast(&g_cond);
    while (g_back) pthread_cond_wait(&g_cond, &g_lock);
    g_held = 0;
  }
  pthread_mutex_unlock(&g_lock);
#ifdef RS_ANDROID_TEST  // RS_ANDROID_LOSE_CONTEXT=1: as a driver that lost the context while the app was away
  if (held && ctx && getenv("RS_ANDROID_LOSE_CONTEXT")) SDL_GL_DestroyContext(ctx);
#endif
  if (held) take(u);
  frame(held, 1);
  return held;
}

void rs_android_lost(void) {
  LOG("the OpenGL context is lost: %s\n", SDL_GetError());
  rs_android_fail("The device took the game's graphics away. Start the game again.");
}
void rs_android_swap(SDL_Window *w) {
  static uint64_t begun;
  rs_android_hud_drawn();
  if (begun) rs_android_pace_worked((int64_t)(SDL_GetTicksNS() - begun));
  if (!SDL_GL_SwapWindow(w) && strstr(SDL_GetError(), "CONTEXT_LOST")) rs_android_lost();
  begun = SDL_GetTicksNS();
  rs_android_hud_swapped();
  rs_android_hud_begin();
}

// SDL calls this on its main thread before it lets the app's thread sleep: the frames held (half a second waited for
// the one under way), the streams closed
static bool life(void *u, SDL_Event *e) {
  (void)u;
  if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
    rs_touch_cancel();
    g_was_playing = atomic_load(&g_playing);
    rs_android_face_background(1);
    rs_aaudio_background(1);
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 500000000;
    if (until.tv_nsec >= 1000000000) until.tv_sec++, until.tv_nsec -= 1000000000;
    pthread_mutex_lock(&g_lock);
    g_back = 1;
    atomic_store(&g_asked, 1);
    if (g_presents && pthread_equal(g_shower, pthread_self())) g_held = g_fresh = 1;
    while (g_presents && !g_held)
      if (pthread_cond_timedwait(&g_cond, &g_lock, &until)) break;
    int held = g_held;
    pthread_mutex_unlock(&g_lock);
    LOG("in the background%s\n", held || !g_presents ? "" : " (a frame is still under way)");
  } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
    pthread_mutex_lock(&g_lock);
    int was = g_back;
    g_back = 0;
    if (g_fresh) g_held = 0;
    atomic_store(&g_asked, 0);
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_lock);
    rs_aaudio_background(g_silent);
    if (was)
      rs_android_face_background(0),
          LOG("in the foreground%s\n", g_was_playing ? ": the song waits in its pause menu" : "");
    if (was && g_was_playing) t_escape(NULL);
    g_was_playing = 0;
  } else if (e->type == SDL_EVENT_LOW_MEMORY) {
    LOG("Android asks for memory back\n");
  }
  return true;
}

__attribute__((constructor)) static void early(void) {
  // before SDL_Init: the back button is ours, and the finger's mouse too
  SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
  // a pen is a finger alone and a mouse a mouse alone, where SDL would make both of each: two clicks a tap
  SDL_SetHint(SDL_HINT_PEN_MOUSE_EVENTS, "0");
  SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
  SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
}
void rs_android_init(void) {
  static const rs_touch_out out = {t_move, t_button, t_wheel, t_escape, bar_flip, NULL};
  rs_touch_init(g_density, &out);
  SDL_AddEventWatch(life, NULL);
}
