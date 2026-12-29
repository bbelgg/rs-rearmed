// Learn & Play main: map the game and the DLLs translated with it into the 4 GB window, bind
// their imports, start the DLLs, and run the game's entry point.
//
// The images (gen_image_pe.py trees linked into this binary):
//   msvcr100        the C runtime; also answers the msvcrt.dll imports of d3dx9_42 and D3DCompiler_42
//   msvcp100        and the C++ one: on Linux these are ours (win-x86/shims/win32_crtown.c) and no images at all, or
//                   Wine's two, whose files are in the program (win-x86/crt/wine/lp_crt.c); Microsoft's, from LP_DLL_DIR,
//                   on Apple's systems and in a build set up with LP_MSCRT=1
//   d3dx9_42        in a build that has it (the Mac's; Linux's set up with LP_BUILD_D3DX=1), and not mapped where the
//                   seam's native one serves instead (native_d3dx below)
//   d3dcompiler_42  with it; rebased to 0x11000000; deferred: d3dx loads it with LoadLibraryA
//   bink2w32        rebased to 0x12000000; in a build that has it (the Mac's; Linux's set up with LP_BUILD_BINK=1), and
//                   not mapped where the videos are native (native_bink below)
//   the game        no --module: the plain rc32_mod
// Everything else the images import is the host's (win-x86/shims: w32_import by name).
//
// env (defaults beside the executable; in an app bundle, see "installed app" below):
//   LP_IMAGE     the game image (lp_image.py)            default <exe dir>/lp_game.exe
//   LP_DLL_DIR   the DLL images that aren't in the program default <exe dir>/dlls
//   LP_GAME_DIR  the Windows game folder ("C:\Rocksmith2014" to the game; read-only: its writes
//                go to LP_USER_DIR/game)                  default <exe dir>/game
//   LP_USER_DIR  every other Windows path                 default <exe dir>/userdata
//   LP_HOME      the installed app's folder (below)
//   LP_ARGS      appended to the game's command line
//   RS_REARMED   0: the game's own title logo (see title_logo)
//   LP_NATIVE_D3DX 0 or 1: D3DX by the translated DLLs or by the seam, in a build that has both (native_d3dx below)
//   LP_LOG       1: first call of each import, 2: every import call
//   LP_LOG_FILES 1: every file the game opens
//   LP_LOG_TO    append the log (stderr) to this file (an app started with `open` has no terminal)
//   LP_FRAME_LOG frames longer than this many ms are logged with what happened in them
//   LP_OWN_CRT   0 or 1: the C runtime by the translated pair or by ours, in a program that has both (own_crt below)
//   LP_NATIVE_BINK 0: the videos by the translated bink2w32.dll, in a build that has it, not by libRSBink
//   LP_QOS       0: the default QoS for the game's threads (not user-interactive / -initiated)
//   RS_LOAD_MODS 0: no mods
//   RS_MODS_PATH the mods: a folder or one library     default LP_HOME/mods (an installed app)
//   RC_HOOK_TRACE hook points to log the raw calls of (rc_hook.h)
//
// The installed app (win-x86/install/lp_install.py app-install): the executable in
// <app>/Contents/MacOS, the image and the DLLs in <app>/Contents/Resources, and everything that
// belongs to the user in LP_HOME (default ~/Library/Application Support/RS Re-ARMed/learn-play),
// as the Mac launcher keeps it in its own folder:
//   game-dir     the Windows game folder, one line (LP_GAME_DIR overrides it): the app's own copy of
//                the game files, game/ (lp_install.py game-copy), so a Steam update or a cleared
//                download folder does not change them. Without game-dir: game/. The copy is complete
//                when game/.rearmed/manifest.json is there; else the app says to refresh it and quits.
//                A game on another drive: game/ is a link to the copy on that drive; when that drive is
//                not connected the app says so and quits.
//   game/.rearmed/steam.env  RS_STEAM_* defaults (the installed DLC and the AppIDs the dlc/
//                archives carry, the first Rocksmith's DLC found owned, the language, the account: the
//                one whose license has Learn & Play) for the offline Steam layer, recorded from Steam
//                when the copy was made (lp_settings.h)
//   settings.env the built-in mods switched off in the installer (lp_settings.h), as the Mac launcher's,
//   options.env every other switch the installer's sheet offers
//   userdata/    LP_USER_DIR: Rocksmith.ini and the game's other writes
//   steam/       RS_STEAM_DATA_DIR: the offline Steam layer's saves (profiles, progress)
//   logs/        last-run.log and previous-run.log (stderr; LP_LOG_TO overrides it; on Linux the start's, rs_lp.py)
//   mods/        every .dylib here is loaded at the start, as on the Mac (mods_guard, rc_mods.c)
// Nothing there is in the bundle, so a reinstall keeps it, and the bundle's signature stays whole.
//
// iPhone and iPad (ios/, experimental): the executable, the image and the DLLs are all in <app>, and LP_HOME is the
// app's Documents folder, which the Finder and the Files app show; ios/deploy_lp.sh copies the game files, the saves
// and the settings into it. No mods: iOS loads no library that isn't signed into the app. The app's own main
// (ios/app) runs lp_main on a thread of its own, and UIKit has the main thread.
// The Metal disk cache is the app's own too (RS_METAL_CACHE_DIR, default
// ~/Library/Caches/rs-rearmed/learn-play/metal), beside the Mac edition's .../rs-rearmed/metal.
//
// Linux (its __linux__ branches, with linux/lp/lp_host.c): the home is learn-play/ in the Linux
// edition's (~/.local/share/rs-rearmed/learn-play; LP_HOME, RS_NATIVE_HOME and XDG_DATA_HOME as there), laid out as
// above; the installed program is in its image/, beside the game's image and the DLLs. The network guard is linked
// into the program and starts first, with its system-call filter, and mods (.so files) load only with the filter in
// force. The window is SDL 3's (linux/lp/lp_window.c). No Metal: no cache, no --warm-shaders, no QoS.
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <TargetConditionals.h>
#endif
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <pthread.h>
#ifdef __APPLE__
#include <pthread/qos.h>
#endif
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../online/online32.h"
#include "lp_settings.h"
#include "rc32.h"
#include "rc_hook.h"
#if defined(__APPLE__) && !TARGET_OS_IPHONE
#include "../../tools/ws7/recomp/app/rc_mods_tell.h"
#endif
#include "rsp_layer.h"
#include "win32_crtown.h"
#include "win32_native.h"
#include "win32_shims.h"
#include "win32_trail.h"
#ifdef __ANDROID__
int rs_android_deploy(const char *package);  // android/app/rs_android_deploy.c
void rs_android_on_crash(void (*report)(int sig, siginfo_t *si, void *uc));  // android/app/rs_android_log.c
#endif
#ifdef __linux__
#include "lp_audio.h"
#include "lp_host.h"
#include "note_timing.h"
#define TARGET_OS_IPHONE 0
#endif

// The 64-bit runtime pieces linked here (rc_tramp, rc_setjmp, rc_thread) look functions up by
// address; for this process that is the 32-bit table.
rc_fn rc_lookup(uint64_t addr) { return rc32_lookup((uint32_t)addr); }

// (a program without them runs on our own C runtime)
extern rc32_module msvcr100_rc32_mod __attribute__((weak)), msvcp100_rc32_mod __attribute__((weak));
// The file of a DLL that the program has in it, and what the log calls the pair: win-x86/crt/wine/lp_crt.c's, linked in
// with Wine's C runtime, to compare with. These answer in a program without it, whose translated pair is Microsoft's
__attribute__((weak)) const unsigned char *lp_crt_file(const char *dll, size_t *n) { return 0; }
__attribute__((weak)) const char *lp_crt_name(void) { return "Microsoft's, translated"; }
rc32_image *rc32_image_add_data(rc32_module *m, const char *path, const uint8_t *d, size_t len);  // rc32_image.c
// optional: without them the game's D3DX and Bink imports go to the seam's native ones (win32_d3dx.c, win32_bink.c)
extern rc32_module d3dx9_42_rc32_mod __attribute__((weak)), d3dcompiler_42_rc32_mod __attribute__((weak));
void rs_feed_start(const char *home);  // overrides/mods/feed.c
void rs_mods_rest(void);  // overrides/mods/mods_shared.c
extern rc32_module bink2w32_rc32_mod __attribute__((weak));

static char exe_dir[PATH_MAX];
static const char *dflt_env(const char *var, const char *rel) {
  const char *v = getenv(var);
  if (!v || !*v) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/%s", exe_dir, rel);
    setenv(var, p, 1);
    v = getenv(var);
  }
  return v;
}

// var, if unset, to dir/rel
static void dflt_env_in(const char *var, const char *dir, const char *rel) {
  const char *v = getenv(var);
  if (v && *v) return;
  char p[PATH_MAX];
  snprintf(p, sizeof p, "%s/%s", dir, rel);
  setenv(var, p, 1);
}

static void mkdir_p(const char *path) {
  char p[PATH_MAX];
  snprintf(p, sizeof p, "%s", path);
  for (char *s = p + 1; *s; s++)
    if (*s == '/') {
      *s = 0;
      mkdir(p, 0755);
      *s = '/';
    }
  mkdir(p, 0755);
}

// A message box before anything else runs (the app has no window yet), then quit.
#if TARGET_OS_IPHONE
void lp_ios_fail(const char *msg);  // ios/app: an alert, then quit
static void fail_alert(const char *msg) {
  fprintf(stderr, "lp: %s\n", msg);
  lp_ios_fail(msg);
}
#elif defined(__linux__)
static void fail_alert(const char *msg) { lp_host_fail(msg); }
#else
static void fail_alert(const char *msg) {
  fprintf(stderr, "lp: %s\n", msg);
  CFStringRef t = CFStringCreateWithCString(0, "RS Re-ARMed Learn & Play", kCFStringEncodingUTF8);
  CFStringRef m = CFStringCreateWithCString(0, msg, kCFStringEncodingUTF8);
  CFOptionFlags r;
  if (t && m) CFUserNotificationDisplayAlert(0, kCFUserNotificationStopAlertLevel, 0, 0, 0, t, m, 0, 0, 0, &r);
  if (t) CFRelease(t);
  if (m) CFRelease(m);
  exit(1);
}
#endif

// A game on another drive: the copy is on that drive too and game/ is a link to it (gamefiles.py). 1 with
// MSG when the link leads nowhere: that drive not connected, or the copy on it gone. (A drive is in /Volumes on the
// Mac; on Linux in /media, /run/media or /mnt.)
static int game_copy_missing(const char *game, char *msg, size_t n) {
#ifdef __linux__
  struct stat st;
  char t[PATH_MAX], target[PATH_MAX], vol[PATH_MAX] = "";
#else
  struct stat st, vs;
  char t[PATH_MAX], target[PATH_MAX], vol[PATH_MAX] = "", vp[PATH_MAX];
#endif
  if (lstat(game, &st) != 0 || !S_ISLNK(st.st_mode) || stat(game, &st) == 0) return 0;
  ssize_t len = readlink(game, t, sizeof t - 1);
  if (len <= 0) return 0;
  t[len] = 0;
  if (t[0] == '/') {
    snprintf(target, sizeof target, "%s", t);
  } else {
    const char *slash = strrchr(game, '/');
    snprintf(target, sizeof target, "%.*s%s", slash ? (int)(slash - game + 1) : 0, game, t);
  }
#ifdef __linux__
  if (lp_host_drive_missing(target, vol, sizeof vol))
#else
  if (!strncmp(target, "/Volumes/", 9) && target[9] && target[9] != '/')
    snprintf(vol, sizeof vol, "%.*s", (int)strcspn(target + 9, "/"), target + 9);
  // mounted: a folder in /Volumes on a volume of its own (not one left there)
  snprintf(vp, sizeof vp, "/Volumes/%s", vol);
  if (*vol && !(stat(vp, &st) == 0 && S_ISDIR(st.st_mode) && stat("/Volumes", &vs) == 0 && st.st_dev != vs.st_dev))
#endif
    snprintf(msg, n, "The drive with the game files (%s) isn't connected. Connect it and start RS Re-ARMed "
             "Learn & Play again.", vol);
  else
    snprintf(msg, n, "The game files on the other drive are gone (%s is not there). Run the RS Re-ARMed "
             "Installer again for a new copy.", target);
  return 1;
}

// The title logo, as the Mac launcher does it: in the copy of the game files static.psarc is a link to
// static.psarc.original or, when the build made it and unless RS_REARMED=0, to static.psarc.rearmed.
// A folder without static.psarc.original (the depot's own, LP_GAME_DIR) is left as it is.
static void title_logo(const char *game) {
  char orig[PATH_MAX], logo[PATH_MAX], link[PATH_MAX], tmp[PATH_MAX], now[PATH_MAX];
  snprintf(orig, sizeof orig, "%s/static.psarc.original", game);
  snprintf(logo, sizeof logo, "%s/static.psarc.rearmed", game);
  snprintf(link, sizeof link, "%s/static.psarc", game);
  snprintf(tmp, sizeof tmp, "%s/static.psarc.link", game);
  if (access(orig, F_OK) != 0) return;
  const char *off = getenv("RS_REARMED");
  const char *want = access(logo, F_OK) == 0 && !(off && !strcmp(off, "0")) ? "static.psarc.rearmed"
                                                                            : "static.psarc.original";
  ssize_t n = readlink(link, now, sizeof now - 1);
  if (n > 0) {
    now[n] = 0;
    if (!strcmp(now, want)) return;
  }
  unlink(tmp);
  if (symlink(want, tmp) != 0 || rename(tmp, link) != 0)
    fprintf(stderr, "lp: static.psarc not linked to %s: %s\n", want, strerror(errno));
}

#if !TARGET_OS_IPHONE && !defined(__linux__)
// Players (RS_MODS_PLAYERS: 4 when not set, 3, or 2 for the game's own), as the Mac launcher does it (launch.sh): the
// menu overlay has a third and a fourth player only when it is made for them. When the setting has changed since it was
// made (the copy has a note of that, .rearmed/overlay-players), cache_overlay.py in LP_HOME makes it again, some
// seconds' work, and its lines are logged. Where their files could not be made the game is started for its two.
// On Linux the start does it before the program runs (linux/install/rs_lp.py, as for the Mac game there), with the
// AppImage's cache_overlay.py: LP_HOME has none.
static void players_follow(const char *game, int want) {
  extern char **environ;
  const char *home = getenv("LP_HOME");
  if (!home) return;
  char mark[PATH_MAX], script[PATH_MAX], line[512];
  snprintf(mark, sizeof mark, "%s/.rearmed/overlay-players", game);
  snprintf(script, sizeof script, "%s/cache_overlay.py", home);
  const int have = access(mark, F_OK) == 0;
  int fd[2];
  if (want == have || access(script, R_OK) != 0 || pipe(fd) != 0) return;
  char *args[] = {"/usr/bin/python3", "-I", script, "players", (char *)game, "learn-play", NULL};
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
  posix_spawn_file_actions_adddup2(&fa, fd[1], 2);
  posix_spawn_file_actions_addclose(&fa, fd[0]);
  pid_t pid;
  const int err = posix_spawn(&pid, args[0], &fa, NULL, args, environ);
  posix_spawn_file_actions_destroy(&fa);
  close(fd[1]);
  FILE *out = err ? NULL : fdopen(fd[0], "r");
  while (out && fgets(line, sizeof line, out)) fprintf(stderr, "[menus] %s%s", line, strchr(line, '\n') ? "" : "\n");
  if (out) fclose(out);
  else close(fd[0]);
  if (err) fprintf(stderr, "[menus] cache_overlay.py not started: %s\n", strerror(err));
  else waitpid(pid, NULL, 0);
}
#endif

static void players_overlay(const char *game) {
#if !TARGET_OS_IPHONE
  if (!game) return;
  const char *p = getenv("RS_MODS_PLAYERS");
  if (!p || !*p) setenv("RS_MODS_PLAYERS", p = "4", 1);  // the start's own answer (RS_MODS_PLAYERS_DEFAULT)
  const int want = !strcmp(p, "3") || !strcmp(p, "4");
  char split[PATH_MAX];
  snprintf(split, sizeof split, "%s/Update/game_split.psarc", game);
#ifndef __linux__
  players_follow(game, want);
#endif
  if (!want || access(split, R_OK) == 0) return;
  fprintf(stderr, "[menus] no files of players 3 and 4 in the copy: the game is for two players\n");
  setenv("RS_MODS_PLAYERS", "2", 1);
#else
  (void)game;
#endif
}

#ifdef __ANDROID__
void rs_android_account(void);  // android/app/rs_android_app.c
#else
// Without Steam's list of accounts (Steam uninstalled), the account whose saves are in the Steam
// layer's folder, when there is exactly one: its saves stay this app's saves.
static void steam_account_default(const char *home_dir) {
  const char *id = getenv("RS_STEAM_ID");
  if ((id && *id) || !home_dir) return;
  char p[PATH_MAX];
#ifdef __linux__
  lp_host_loginusers(p, sizeof p);  // (Steam's folder: RS_STEAM_DIR, which the start sets, else the usual places)
#else
  snprintf(p, sizeof p, "%s/Library/Application Support/Steam/config/loginusers.vdf", home_dir);
#endif
  if (access(p, F_OK) == 0) return;
  const char *data = getenv("RS_STEAM_DATA_DIR");
  DIR *d = data ? opendir(data) : 0;
  if (!d) return;
  unsigned long long account = 0;
  int n = 0;
  struct dirent *e;
  while ((e = readdir(d))) {
    char *end;
    unsigned long long a = strtoull(e->d_name, &end, 10);
    snprintf(p, sizeof p, "%s/%s/221680", data, e->d_name);
    struct stat st;
    if (*e->d_name && !*end && a && stat(p, &st) == 0 && S_ISDIR(st.st_mode)) {
      account = a;
      n++;
    }
  }
  closedir(d);
  if (n == 1) {
    snprintf(p, sizeof p, "%llu", 76561197960265728ULL + account);
    setenv("RS_STEAM_ID", p, 1);
  }
}
#endif

// The installed app's Metal disk cache, the game's and the warm-up's.
static void metal_cache_default(void) {
#ifndef __linux__  // (no Metal there)
  char caches[PATH_MAX];
  snprintf(caches, sizeof caches, "%s/Library/Caches/rs-rearmed/learn-play", getenv("HOME") ? getenv("HOME") : "/tmp");
  dflt_env_in("RS_METAL_CACHE_DIR", caches, "metal");
#endif
}

#ifdef __linux__
static void user_home(char *home, size_t n);
#endif

static int in_bundle(void) {
#ifdef __linux__
  char home[PATH_MAX];  // (installed: the program in <home>/image)
  user_home(home, sizeof home);
  return lp_host_installed(exe_dir, home);
#endif
  size_t n = strlen(exe_dir);
#if TARGET_OS_IPHONE
  static const char tail[] = ".app";
#else
  static const char tail[] = ".app/Contents/MacOS";
#endif
  return n >= sizeof tail && !strcmp(exe_dir + n - (sizeof tail - 1), tail);
}

static void user_home(char *home, size_t n) {
  const char *h = getenv("LP_HOME");
  if (h && *h)
    snprintf(home, n, "%s", h);
#ifdef __linux__
  else
    lp_host_home(home, n);
#else
  else if (TARGET_OS_IPHONE)
    snprintf(home, n, "%s/Documents", getenv("HOME") ? getenv("HOME") : "/tmp");
  else
    snprintf(home, n, "%s/Library/Application Support/RS Re-ARMed/learn-play", getenv("HOME") ? getenv("HOME") : "/tmp");
#endif
}

// What to load from the mods folder, and the network guard before it. The game itself has no way to the
// network here (win32_net.c refuses its calls, and no host socket call is linked in), but a mod is native
// code and could make one; so with mods the process runs as the Mac edition's always does, with libnetguard
// inserted, which takes starting again: dyld only inserts at a start. No guard, no mods. The message waits
// for the log (mods_message).
static const char *mods_folder, *mods_message;

#ifdef __linux__
// On Linux the guard is linked into the program and started first (lp_host_guard): mods load from <home>/mods (or
// RS_MODS_PATH) only with its system-call filter in force, as in the Mac game's Linux program (linux/src/patch.c).
static int guard_filter = -1;

static void mods_guard(char **argv) {
  static char dflt[PATH_MAX];
  char home[PATH_MAX];
  (void)argv;
  user_home(home, sizeof home);
  snprintf(dflt, sizeof dflt, "%s/mods", home);
  const char *where = rc_mods_where(dflt);
  if (!where || !rc_mods_count(where)) return;
  if (guard_filter) {
    mods_message = "[rc] mods not loaded: the network guard's system-call filter could not be set";
    return;
  }
  mods_folder = where;
}
#else
static int netguard_loaded(void) {
  char path[PATH_MAX], want[PATH_MAX], got[PATH_MAX];
  snprintf(path, sizeof path, "%s/libnetguard.dylib", exe_dir);
  if (!realpath(path, want)) return 0;
  for (uint32_t k = 0, n = _dyld_image_count(); k < n; k++) {
    const char *name = _dyld_get_image_name(k);
    if (strstr(name, "/libnetguard.dylib") && realpath(name, got) && !strcmp(got, want)) return 1;
  }
  return 0;
}

static void mods_guard(char **argv) {
  static char dflt[PATH_MAX], guard[PATH_MAX], log[PATH_MAX];
  if (TARGET_OS_IPHONE) {  // no library from outside the app loads, and no inserted guard
    (void)argv;
    mods_message = "[rc] mods not loaded: none on iPhone and iPad";
    return;
  }
  if (in_bundle()) {
    char home[PATH_MAX];
    user_home(home, sizeof home);
    snprintf(dflt, sizeof dflt, "%s/mods", home);
    snprintf(log, sizeof log, "%s/logs", home);
  }
  const char *where = rc_mods_where(dflt);
  if (!where) return;
  if (netguard_loaded()) {
    mods_folder = where;
    return;
  }
  if (!rc_mods_count(where)) return;  // a mod copied in from here on waits for the next start
  snprintf(guard, sizeof guard, "%s/libnetguard.dylib", exe_dir);
  if (access(guard, R_OK) != 0) {
    mods_message = "[rc] mods not loaded: no libnetguard.dylib beside the app";
    return;
  }
  if (getenv("LP_MODS_GUARD")) {
    mods_message = "[rc] mods not loaded: the network guard did not load";
    return;
  }
  setenv("LP_MODS_GUARD", "1", 1);
  const char *inserted = getenv("DYLD_INSERT_LIBRARIES");
  char *both = NULL;
  if (inserted && *inserted && asprintf(&both, "%s:%s", guard, inserted) < 0) both = NULL;
  setenv("DYLD_INSERT_LIBRARIES", both ? both : guard, 1);
  if (*log) {
    mkdir_p(log);
    strlcat(log, "/netguard.log", sizeof log);
    setenv("RS_NETGUARD_LOG", log, 0);
  }
  char self[PATH_MAX];
  uint32_t sz = sizeof self;
  if (!_NSGetExecutablePath(self, &sz)) execv(self, argv);
  mods_message = "[rc] mods not loaded: the app could not start again with the network guard";
}
#endif

// An installed app: the defaults from LP_HOME (see the top of this file). 0 when this executable
// is not in an app bundle (a build's out/ directory: the defaults beside it).
static int installed_defaults(void) {
  if (!in_bundle()) return 0;
  size_t n = strlen(exe_dir);
  char res[PATH_MAX], home[PATH_MAX];
#ifdef __linux__
  (void)n;
  snprintf(res, sizeof res, "%s", exe_dir);  // the image and the DLLs beside the program, in <home>/image
#else
  snprintf(res, sizeof res, "%.*s/Resources", (int)(n - strlen("/MacOS")), exe_dir);
  if (TARGET_OS_IPHONE) snprintf(res, sizeof res, "%s", exe_dir);  // a flat bundle
#endif
  dflt_env_in("LP_IMAGE", res, "lp_game.exe");
  dflt_env_in("LP_DLL_DIR", res, "dlls");
  user_home(home, sizeof home);
  setenv("LP_HOME", home, 1);
  if (!getenv("LP_GAME_DIR") || !*getenv("LP_GAME_DIR")) {
    char f[PATH_MAX], line[PATH_MAX] = "";
    snprintf(f, sizeof f, "%s/game-dir", home);
    FILE *g = fopen(f, "r");
    if (g) {
      if (!fgets(line, sizeof line, g)) line[0] = 0;
      fclose(g);
    }
    line[strcspn(line, "\r\n")] = 0;
    if (*line)
      setenv("LP_GAME_DIR", line, 1);
    else
      dflt_env_in("LP_GAME_DIR", home, "game");
    // the installed game files: the app's own copy, complete only with its manifest (written last)
    char m[PATH_MAX], meta[PATH_MAX], why[2 * PATH_MAX];
    if (game_copy_missing(getenv("LP_GAME_DIR"), why, sizeof why)) fail_alert(why);
    snprintf(meta, sizeof meta, "%s/.rearmed", getenv("LP_GAME_DIR"));
    snprintf(m, sizeof m, "%s/manifest.json", meta);
#ifndef __linux__
    // macOS's privacy answer for a folder or a drive reads as "not permitted", not as a missing file. Files &
    // Folders lists only the apps macOS has asked; one it never asked is added under Full Disk Access.
    if (access(m, F_OK) != 0 && (errno == EPERM || errno == EACCES))
      fail_alert("macOS is not letting RS Re-ARMed Learn & Play read the game files. In System Settings, open "
                 "Privacy & Security, then Files & Folders, turn on Removable Volumes (or the folder) for RS "
                 "Re-ARMed Learn & Play, and start it again. If it is not in that list, add it under Full Disk "
                 "Access with the + button instead (it is in Applications in your home folder).");
    if (access(m, F_OK) != 0 && TARGET_OS_IPHONE)
      fail_alert("RS Re-ARMed Learn & Play has no copy of the game files. Copy them from a Mac with ios/deploy_lp.sh "
                 "(or into the app's folder in the Finder or the Files app: game/, with game/.rearmed/manifest.json).");
#endif
#ifdef __ANDROID__  // (android/deploy.py)
    if (access(m, F_OK) != 0)
      fail_alert(access(meta, F_OK) == 0
                     ? "The copy of the game files stopped before its end. Copy them from your PC again."
                     : "The game files are not on this device yet. Copy them from your PC first.");
#elif defined(__linux__)  // (the Linux edition's setup: rs_install.py, linux/install/rs_lp.py)
    if (access(m, F_OK) != 0)
      fail_alert(access(meta, F_OK) == 0
                     ? "The copy of the game files is incomplete (a copy or refresh was stopped). Open the RS "
                       "Re-ARMed Installer, choose Learn & Play and click Refresh Game Files (or run rs-rearmed "
                       "refresh --learn-play)."
                     : "RS Re-ARMed Learn & Play has no copy of the game files. Install it again in the RS Re-ARMed "
                       "Installer, with Learn & Play chosen (or run rs-rearmed setup --learn-play).");
#else
    if (access(m, F_OK) != 0)
      fail_alert(access(meta, F_OK) == 0
                     ? "The copy of the game files is incomplete (a copy or refresh was stopped). Open the RS "
                       "Re-ARMed Installer and click Refresh Game Files (or run tools/play-native/learn-play.sh "
                       "--refresh)."
                     : "RS Re-ARMed Learn & Play has no copy of the game files. Run the RS Re-ARMed Installer "
                       "(or tools/play-native/learn-play.sh) again.");
#endif
  }
  dflt_env_in("LP_USER_DIR", home, "userdata");
  dflt_env_in("RS_STEAM_DATA_DIR", home, "steam");
  metal_cache_default();
  mkdir_p(getenv("LP_USER_DIR"));
  mkdir_p(getenv("RS_STEAM_DATA_DIR"));
  char steam_env[PATH_MAX];  // the Steam facts the copy recorded (lp_settings.h)
  snprintf(steam_env, sizeof steam_env, "%s/.rearmed/steam.env", getenv("LP_GAME_DIR"));
#ifdef __ANDROID__
  const char *id = getenv("RS_STEAM_ID");
  const int by_hand = id && *id;
  lp_steam_env_apply(steam_env);
  if (!by_hand) rs_android_account();
#else
  lp_steam_env_apply(steam_env);
  steam_account_default(getenv("HOME"));
#endif
#ifdef __linux__
  // logs/last-run.log is the start's (linux/install/rs_lp.py, as the Mac game's), on a terminal as well: the output
  // is left where it goes, a line at a time where that is the log or the start's copy of it to a terminal
  setvbuf(stdout, 0, _IOLBF, 0);
#else
  // stderr to logs/last-run.log (the previous run's kept), unless it goes elsewhere already: an
  // app started from the Finder has no terminal
  const char *log_to = getenv("LP_LOG_TO");
  if ((!log_to || !*log_to) && !isatty(2)) {
    char logs[PATH_MAX], last[PATH_MAX], prev[PATH_MAX];
    snprintf(logs, sizeof logs, "%s/logs", home);
    mkdir_p(logs);
    snprintf(last, sizeof last, "%s/last-run.log", logs);
    snprintf(prev, sizeof prev, "%s/previous-run.log", logs);
    if (rename(last, prev) && errno != ENOENT) unlink(last);
    if (freopen(last, "w", stderr)) setvbuf(stderr, 0, _IOLBF, 0);
  }
#endif
  return 1;
}

// a fault in translated code: say where in the guest window it was, and the host stack from the fault: the pc, the
// link register, then the frame-pointer chain (the translated functions are F_<guest address>: `atos -o rs2014_lp
// -l LOAD PC...` names them)
static void on_fault(int sig, siginfo_t *si, void *uc) {
#ifdef __linux__
  lp_host_fault(sig, si, uc, rc_mem);  // (the pc, the word at the stack pointer, the frame-pointer chain: addr2line)
  w32_input_script_end();
#ifndef __ANDROID__  // (there Android's own handler is next: rs_android_on_crash)
  signal(sig, SIG_DFL);
#endif
#else
  uint8_t *a = si->si_addr;
  char m[160];
  int n;
  if (rc_mem && a >= rc_mem && a < rc_mem + (1ull << 32))
    n = snprintf(m, sizeof m, "\nlp: signal %d: guest address 0x%x\n", sig, (uint32_t)(a - rc_mem));
  else
    n = snprintf(m, sizeof m, "\nlp: signal %d: host address %p\n", sig, (void *)a);
  write(2, m, (size_t)n);
  const ucontext_t *u = uc;
  if (u && u->uc_mcontext) {
    const uint64_t *fp = (const uint64_t *)u->uc_mcontext->__ss.__fp;
    Dl_info self = {0};
    dladdr((const void *)on_fault, &self);  // this executable's load address (not image 0: libnetguard is inserted)
    n = snprintf(m, sizeof m, "lp: stack (atos -l %p): %llx %llx", self.dli_fbase,
                 (unsigned long long)u->uc_mcontext->__ss.__pc, (unsigned long long)u->uc_mcontext->__ss.__lr);
    write(2, m, (size_t)n);
    void *pcs[50] = {(void *)u->uc_mcontext->__ss.__pc, (void *)u->uc_mcontext->__ss.__lr};
    int npcs = 2;
    // a caller's frame is above its callee's: a chain that doesn't go up is not one (a register the fault left
    // as something else), and reading on would fault here
    for (int k = 0; k < 48 && fp && !((uintptr_t)fp & 7) && fp[1]; k++) {
      n = snprintf(m, sizeof m, " %llx", (unsigned long long)fp[1]);
      write(2, m, (size_t)n);
      pcs[npcs++] = (void *)fp[1];
      const uint64_t *up = (const uint64_t *)fp[0];
      if (up <= fp) break;
      fp = up;
    }
    write(2, "\n", 1);
    rc_mods_in_stack(pcs, npcs);
  }
  w32_input_script_end();
  signal(sig, SIG_DFL);
#endif
}

// LP_NATIVE_...=0 asks for a translated DLL in the place of the seam's own code: 1 when it does and the program has the DLL
static int translated_asked(const char *native, const rc32_module *dll, const char *file, const char *build) {
  const char *e = getenv(native);
  if (!e || *e != '0') return 0;
  if (!dll) fprintf(stderr, "lp: %s=0: there is no translated %s in this program (a setup with %s=1 puts it in)\n", native, file, build);
  return dll != 0;
}

// D3DX: the seam's native one (win-x86/shims/win32_d3dx.c), or Microsoft's translated where the build has it.
// LP_NATIVE_D3DX=1 or 0 picks in such a build. Without it, Linux takes the native one; Apple's systems keep the
// translated one until the native one has been run there (docs/windows/details/PLAN.md).
static int native_d3dx(void) {
  const rc32_module *dll = &d3dx9_42_rc32_mod;
  const char *e = getenv("LP_NATIVE_D3DX");
  if (translated_asked("LP_NATIVE_D3DX", dll, "d3dx9_42.dll", "LP_BUILD_D3DX")) return 0;
  if (!dll || (e && *e)) return 1;
#ifdef __linux__
  return 1;
#else
  return 0;
#endif
}

// The C runtime: ours (win-x86/shims/win32_crtown.c) where no translated pair is linked in. With one, that is what runs,
// unless LP_OWN_CRT=1; and always under a translated D3DX, which takes names that the game doesn't and ours hasn't.
static int own_crt(int d3dx) {
  const rc32_module *dll = &msvcr100_rc32_mod;
  const char *e = getenv("LP_OWN_CRT");
  int asked = e && *e ? *e != '0' : -1;
  if (!dll && !asked) fprintf(stderr, "lp: LP_OWN_CRT=0: this program has no other C runtime\n");
  if (dll && asked == 1 && !d3dx) fprintf(stderr, "lp: LP_OWN_CRT=1: not under the translated D3DX\n");
  return !dll || (asked == 1 && d3dx);
}

// The videos: the seam's player over libRSBink (win-x86/shims/win32_bink.c), where that library is beside the program, as
// on Linux; else the game's bink2w32.dll, translated, where the build has it, as on Apple's systems. LP_NATIVE_BINK=0
// takes the DLL where there are both.
static int native_bink(void) {
  const rc32_module *dll = &bink2w32_rc32_mod;
  int native = !translated_asked("LP_NATIVE_BINK", dll, "bink2w32.dll", "LP_BUILD_BINK") && w32_bink_native();
  fprintf(stderr, "lp: videos: %s\n", native ? "native" : dll ? "bink2w32.dll, translated" : "none: no libRSBink and no bink2w32.dll");
  return native || !dll;
}

#ifdef __linux__
// The open libraries inside the game whose work the seam does natively (win32_native.h: each with its switch), in one line,
// as the Mac game's program on Linux says which of that game's functions it replaces. (On Apple's systems the game's own
// run without a switch.)
static void log_libraries(void) {
  static w32_native *const part[] = {&w32_native_inflate, &w32_native_crypto, &w32_native_png, &w32_native_jpeg,
                                     &w32_native_vorbis, &w32_native_kissfft};
  char native[256] = "", own[256] = "";
  for (size_t k = 0; k < sizeof part / sizeof *part; k++) {
    char *to = w32_native_mode(part[k], part[k]->original != NULL) == W32_NATIVE ? native : own;
    size_t n = strlen(to);
    snprintf(to + n, sizeof native - n, "%s%s", n ? ", " : "", part[k]->what);
  }
  fprintf(stderr, "lp: the game's libraries: native: %s%s%s\n", *native ? native : "none", *own ? "; its own: " : "", own);
}
#endif

typedef struct { uint32_t entry; int rc; } run_arg;
static void *run_game(void *p) {
  run_arg *r = p;
#ifdef __linux__
  pthread_setname_np(pthread_self(), "w32 game");  // for top, perf and LP_THREAD_CPU
#else
  pthread_setname_np("w32 game");  // for sample, Instruments and LP_THREAD_CPU
#endif
  rc_ctx *c = rc32_thread_ctx();
  w32_trail_start();  // what this thread comes to in the scene is fetched ahead, once it has been through a frame
  fprintf(stderr, "lp: starting the DLLs (DllMain PROCESS_ATTACH)\n");
  if (rc32_images_init(c)) {
    fprintf(stderr, "lp: a DLL failed to start\n");
    exit(1);
  }
  fprintf(stderr, "lp: DLLs started; entering the game at 0x%x (WinMainCRTStartup)\n", r->entry);
  uint32_t code = rc32_call(c, r->entry, 0, 0, 0, 0, 0);
  fprintf(stderr, "lp: the game's entry returned %u\n", code);
  rc32_images_fini();
  r->rc = (int)code;
  w32_host_exit((int)code);  // the game's other threads still run, as at ExitProcess
}

void lp_window_loop(void);  // lp_window.m
void lp_mods_init(void);     // win32_overrides.c
void lp_display_init(void);  // win32_overrides.c
void w32_loops_init(void);   // win32_loops.c
void w32_block_init(void);   // win32_block.c
void w32_archives_init(void);  // win32_archive.c

#ifndef __linux__  // (Linux: lp_host_warm_shaders)
int rs_gfx_warm_only(double max_seconds, double interval, FILE *out);  // libRSOpenGL

// --warm-shaders: the install's shader warm-up (tools/play-native/warm-shaders.sh), as the Mac app's:
// no window, nothing of the game loaded, in the installed app's own executable because Metal's
// shader cache belongs to the app. Exit 0 ready, 1 timed out, 2 no Metal.
static int warm_shaders(void) {
  if (in_bundle()) metal_cache_default();
  const char *e = getenv("RS_METAL_WARM_MAX_SECONDS");
  double max_s = e && *e ? atof(e) : 3600;
  setvbuf(stdout, 0, _IOLBF, 0);
  return rs_gfx_warm_only(max_s > 0 ? max_s : 3600, 0.5, stdout);
}
#endif

// iOS: the app's main (ios/app) runs this on a thread of its own; non-zero is a start that failed, which the app
// says before it quits.
#if TARGET_OS_IPHONE
int lp_main(int argc, char **argv) {
#elif defined(__ANDROID__)  // SDL's activity loads the app's library and calls this, on a thread of its own
int SDL_main(int argc, char **argv);
__attribute__((visibility("default"))) int SDL_main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
#ifdef __linux__
  lp_host_exe_dir(exe_dir, sizeof exe_dir);
  for (int i = 1; i < argc; i++)
    if (!strcmp(argv[i], "--warm-shaders")) return lp_host_warm_shaders();
  {  // the network guard and its filter, before anything else
    char home[PATH_MAX];
    user_home(home, sizeof home);
    guard_filter = lp_host_guard(home);
  }
#ifdef __ANDROID__
  // the owner's PC copies files to the app's folder: this start's whole work (android/deploy.py)
  if (argc > 2 && !strcmp(argv[1], "--deploy")) _exit(rs_android_deploy(argv[2]) ? 1 : 0);
#endif
#else
  char self[PATH_MAX];
  uint32_t sz = sizeof self;
  if (_NSGetExecutablePath(self, &sz) || !realpath(self, exe_dir)) snprintf(exe_dir, sizeof exe_dir, ".");
  char *sl = strrchr(exe_dir, '/');
  if (sl) *sl = 0;
  for (int i = 1; i < argc; i++)
    if (!strcmp(argv[i], "--warm-shaders")) return warm_shaders();
#endif
  // An installed app's settings.env and options.env, before anything reads a switch (RS_LOAD_MODS in
  // mods_guard, RS_REARMED, the mods' own); logged once the log is set up.
  static char settings[PATH_MAX], options[PATH_MAX];
  if (in_bundle()) {
    char home[PATH_MAX];
    user_home(home, sizeof home);
    snprintf(settings, sizeof settings, "%s/settings.env", home);
    lp_settings_apply(settings);
    snprintf(options, sizeof options, "%s/options.env", home);
    lp_options_apply(options);
  }
#ifndef __linux__
  rsp_layer_env(0);  // (before anything starts Metal: RS_METAL_HUD; Learn & Play has no OpenGL renderer)
#endif
  mods_guard(argv);  // may start this process again: before the log is turned over
  int installed = installed_defaults();
  const char *image = dflt_env("LP_IMAGE", "lp_game.exe");
  const char *dlls = dflt_env("LP_DLL_DIR", "dlls");
  dflt_env("LP_GAME_DIR", "game");
  dflt_env("LP_USER_DIR", "userdata");
  const char *log_to = getenv("LP_LOG_TO");
  if (log_to && *log_to && freopen(log_to, "a", stderr)) setvbuf(stderr, 0, _IOLBF, 0);
  fprintf(stderr, "lp: game folder %s, user folder %s\n", getenv("LP_GAME_DIR"), getenv("LP_USER_DIR"));
  if (installed) fprintf(stderr, "lp: installed app, settings and saves in %s\n", getenv("LP_HOME"));
  if (*settings) lp_settings_log(settings, stderr);
  if (*options) lp_options_log(options, stderr);
  if (installed) lp_steam_env_log(stderr);
  title_logo(getenv("LP_GAME_DIR"));
  if (installed) players_overlay(getenv("LP_GAME_DIR"));
#ifdef __linux__
  rs_notes_sound_early = lp_audio_notes_early;  // (overrides/mods/note_timing.h)
#endif
  lp_mods_init();
  lp_display_init();  // a saved Exclusive Fullscreen resolution that isn't a display mode here
  w32_loops_init();   // the game's long loops with nothing to do in them
  w32_block_init();   // the sound engine's block (RS_WWISE_BLOCK), whose edits come before the mods
  w32_archives_init();  // of the mounted archives, those that have a file are asked for it
#ifdef __linux__
  // the sound (linux/lp/lp_audio.c): its system chosen with the guard's filter in force and before the image, as
  // the Mac game's program on Linux does it
  lp_audio_init(getenv("LP_USER_DIR"), getenv("LP_GAME_DIR"));
#endif

#ifdef __ANDROID__
  rs_android_on_crash(on_fault);
#else
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
#endif

  if (rc32_mem_init()) return 1;
  w32_init();
  rc32_end_run = w32_host_exit;  // code the build left out, reached after all (rc32.h): the run ends as at an exit

  static const struct { rc32_module *m; const char *file; int defer; } dll[] = {
      {&msvcr100_rc32_mod, "msvcr100.dll", 0},
      {&msvcp100_rc32_mod, "msvcp100.dll", 0},
      {&d3dx9_42_rc32_mod, "d3dx9_42.dll", 0},
      {&d3dcompiler_42_rc32_mod, "d3dcompiler_42.dll", 1},
      {&bink2w32_rc32_mod, "bink2w32.dll", 0},
  };
  int d3dx = native_d3dx(), bink = native_bink(), ours = own_crt(d3dx);
  const rc32_module *msvcr100 = ours ? &w32_own_msvcr100 : &msvcr100_rc32_mod;
  fprintf(stderr, "lp: C runtime: %s\n", ours ? "our own" : lp_crt_name());
  fprintf(stderr, "lp: D3DX: %s\n", d3dx ? "native" : "Microsoft's, translated");
  if (ours && !w32_crtown_add(0)) return 1;
  for (size_t k = ours ? 2 : 0; k < sizeof dll / sizeof dll[0]; k++) {
    if (d3dx && !strncmp(dll[k].file, "d3d", 3)) continue;
    if (bink && !strcmp(dll[k].file, "bink2w32.dll")) continue;
    if (!dll[k].m) {
      fprintf(stderr, "lp: %s not built in: LoadLibrary of it fails\n", dll[k].file);
      continue;
    }
    char p[PATH_MAX];
    size_t n;
    const unsigned char *own = lp_crt_file(dll[k].file, &n);
    snprintf(p, sizeof p, "%s/%s", own ? "the program's own" : dlls, dll[k].file);
    rc32_image *im = own ? rc32_image_add_data(dll[k].m, p, own, n) : rc32_image_add(dll[k].m, p);
    if (!im) {
      fprintf(stderr, "lp: cannot map %s\n", p);
      return 1;
    }
    if (dll[k].defer) rc32_image_defer(im);
    fprintf(stderr, "lp: mapped %s at 0x%x (%d functions)\n", dll[k].file, rc32_image_base(dll[k].file), *dll[k].m->table_len);
  }
  rc32_image_alias("msvcr100.dll", "msvcrt.dll");  // d3dx9_42's and D3DCompiler_42's C runtime
  if (!rc32_image_add(&rc32_mod, image)) {
    fprintf(stderr, "lp: cannot map the game image %s\n", image);
    return 1;
  }
  // native libm for msvcr100's _CIpow & co. (docs/windows/DESIGN.md "Libraries"), before the binding
  fprintf(stderr, "lp: %d native msvcr100 math overrides\n", w32_crtmath_register());
  fprintf(stderr, "lp: %d native msvcr100 memory overrides\n", w32_crtmem_register());
  fprintf(stderr, "lp: %d native msvcr100 formatting overrides\n", w32_crtfmt_register(msvcr100));
  fprintf(stderr, "lp: %d native msvcr100 string, number and calendar overrides\n", w32_crt_register(msvcr100));
  fprintf(stderr, "lp: %d native msvcr100 heap overrides\n", w32_crtheap_register());
  fprintf(stderr, "lp: %d native msvcr100 exception overrides\n", w32_crteh_register());
  fprintf(stderr, "lp: %d native msvcr100 start-up overrides\n", w32_crtstart_register(msvcr100));
  fprintf(stderr, "lp: %d native msvcp100 overrides\n", w32_crtstream_register());
  fprintf(stderr, "lp: %d native msvcr100 file overrides\n", w32_crtfile_register(msvcr100));
#ifdef __linux__
  log_libraries();
#endif
  if (rc32_images_bind()) {
    fprintf(stderr, "lp: cannot bind the imports\n");
    return 1;
  }
  // The offline online layer (win-x86/online): RSConnect's vtables patched before the game runs.
  on32_install(&on32_learn_play);
  // The mods, with the images mapped and the game not started, as on the Mac: a mod's constructor registers
  // its hooks (rc_hook.h).
  if (mods_message) fprintf(stderr, "%s\n", mods_message);
  // A mod finds its settings in the game folder, the working directory on the Mac
  if (mods_folder && installed && chdir(getenv("LP_GAME_DIR")))
    fprintf(stderr, "lp: cannot go to the game folder %s: %s\n", getenv("LP_GAME_DIR"), strerror(errno));
  if (mods_folder) rc_mods_load(mods_folder);
#if defined(__APPLE__) && !TARGET_OS_IPHONE
  rc_mods_tell();
#endif
  rs_mods_rest();  // the built-in features a mod may stand in for, when no mod was loaded
  rs_feed_start(rc_mods_home());  // RS_FEED: the companion feed (overrides/mods/feed.c)
  rc_hook_trace_init();  // RC_HOOK_TRACE, RS_MODS_TIME
  uint32_t base = rc32_image_base(0);
  uint32_t lfanew = *(uint32_t *)RC32_H(base + 0x3c), entry = base + *(uint32_t *)RC32_H(base + lfanew + 40);
  fprintf(stderr, "lp: mapped the game at 0x%x (%d functions, %d imports), entry 0x%x\n", base, rc32_table_len,
          rc32_imports_len, entry);

  // the guest runs on a thread with a large host stack: translated code nests deeper there than
  // the x86 code did on its own stack
  // static: on iOS lp_main returns (its thread ends) while the game's thread still reads it
  static run_arg r;
  r.entry = entry;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256u << 20);
  // the game's thread runs the frame: the scheduler should not leave it waiting behind other
  // work on a busy machine (frames of 100 ms and more with it at the default QoS)
  // (LP_QOS=0: the default QoS everywhere, as before)
#ifndef __linux__  // (Linux has no QoS classes: LP_QOS means nothing there)
  const char *qos = getenv("LP_QOS");
  if (!qos || *qos != '0') pthread_attr_set_qos_class_np(&at, QOS_CLASS_USER_INTERACTIVE, 0);
#endif
#ifdef __linux__
  lp_window_init();  // SDL's start, on the main thread before the game's (linux/lp/lp_window.c)
#endif
  pthread_t t;
  if (pthread_create(&t, &at, run_game, &r)) {
    fprintf(stderr, "lp: cannot start the game thread\n");
    return 1;
  }
  pthread_detach(t);
#if !TARGET_OS_IPHONE
  lp_window_loop();  // AppKit on the main thread; the game's thread exits the process
#endif
  return 0;
}
