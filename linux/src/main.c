// rs-rearmed for Linux: the Mac game's image loaded and run as it is on x86-64 (loader.c, patch.c), and on arm64 its
// translation run in its place (translated.c, docs/linux/ARM64.md), with the same options and the same lines. See rsl.h
// and docs/linux/DESIGN.md.
//
//   rs-rearmed [--image FILE] --bind-only    map and bind, say who answers the imports
//   rs-rearmed [--image FILE] --init-only    and run the static initializers
//   rs-rearmed [--image FILE] --boot DIR     and call the game's GameBootstrap, with DIR as the game's folder
//   --frames N                               with --boot: then N calls of the game's GameFrame
//   rs-rearmed [--image FILE] --run DIR      the game in a window, DIR being the game's folder (needs SDL 3)
//       --frames N    stop after N frames         --size WxH        the window's size (1280x720; 800x600 at least)
//       --picture FILE --picture-frame N          save frame N as a PPM file
//       --picture FILE --picture-every N          or every Nth frame, as FILE.<frame>.ppm
//       --keys 600:return,900:down                keys typed by a script, each at its frame
//   rs-rearmed [--image FILE] --video FILE   one of the game's videos (a .bk2 file) decoded through the game's Bink
//                                            library, with a hash of each frame's picture and sound (video.c)
//       --video-preload                      read whole first, with no thread reading ahead, and not paced
//   rs-rearmed --hdr-test [--hdr-save FILE]  the HDR test picture, with no game: white and the peak set by the arrow
//                                            keys, which Enter writes to FILE (hdr_picture.c)
//   --count                                  count each import's calls, and list them
//   --no-overrides                           leave every game function as it is (the online services too)
//   --survey                                 with --boot: a function with no answer is noted and returns 0, and
//                                            the run goes on, to list what the game's start asks for
//
// The image is the decrypted one tools/steamless/decrypt.py writes: --image, else $RC_IMAGE, else
// build/steamless/Rocksmith2014_x64_decrypted under the current folder. Exit status: 0; 1 for an image that cannot
// be loaded, or a processor without what its code uses; 2 for what is not written yet; 3 when the game reached an
// import with no answer; 4 for a fault; the signal SIGALRM if the report of either waits five seconds.
#define _GNU_SOURCE
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "rc_target_names.h"  // the game's addresses by name: tools/targets/mac-x64, through targets.py
#include "rc_hook.h"
#include "rsl.h"
#ifdef RSL_HAVE_AUDIO
#include "rsl_audio.h"
#endif
#ifdef __ANDROID__
#include "mac_android.h"
#include "rs_android.h"
#endif

void rs_feed_start(const char *home);  // tools/ws7/recomp/overrides/mods/feed.c
void rs_mods_rest(void);  // tools/ws7/recomp/overrides/mods/mods_shared.c

#if defined(__x86_64__)
// A game function by its address, called as it is, and a word of the game's at its own address
#define GAME_AT(name) ((uintptr_t)RC_ADDR_##name)
#else
// A call into the translated game, on the big native stack (tools/ws7/recomp/app/seam_platform.c, the shell's seam),
// and the game's words where the runtime mapped its image (rc_slide: 0 when at its own address)
uint64_t rcapp_gcall(uint64_t vmaddr, int nargs, const uint64_t *args);
extern uint64_t rc_slide;
#define GAME_AT(name) ((uintptr_t)(rc_slide + RC_ADDR_##name))
#endif

// FOLDER and the folders it is in, as mkdir -p makes them: 0, or -1 with errno.
static int make_folders(const char *folder) {
  char p[2048];
  if (snprintf(p, sizeof p, "%s", folder) >= (int)sizeof p) return errno = ENAMETOOLONG, -1;
  for (char *s = strchr(p + 1, '/');; s = strchr(s + 1, '/')) {
    if (s) *s = 0;
    if (*p && mkdir(p, 0755) && errno != EEXIST) return -1;
    if (!s) return 0;
    *s = '/';
  }
}

// NAME's default: VALUE where the environment has none, or an empty one (as the Mac launcher and the start read an
// empty value: not set)
static void setenv_default(const char *name, const char *value) {
  const char *v = getenv(name);
  if (!v || !*v) setenv(name, value, 1);
}

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

#ifdef __ANDROID__  // SDL's activity loads the app's library and calls this, on a thread of its own
int SDL_main(int argc, char **argv);
__attribute__((visibility("default"))) int SDL_main(int argc, char **argv) {
  extern char **environ;
  char **envp = environ;
#else
int main(int argc, char **argv, char **envp) {
#endif
  // A line at a time where the output is a file or a pipe (logs/last-run.log, the installer's copy of it to a
  // terminal), as on a terminal: what the game said last before it ended is there.
  setvbuf(stdout, NULL, _IOLBF, 0);
#if defined(__x86_64__)
  // The game's code is the Mac build's, run as it is: it uses SSE3 and SSSE3 (no SSE4 or AVX), which every
  // x86-64 processor has but AMD's before 2011 (Phenom, Athlon II) and Intel's before the Core 2 (Pentium 4, D).
  // (On arm64 its translation runs, which asks nothing of the processor's.)
  __builtin_cpu_init();
  if (!__builtin_cpu_supports("sse3") || !__builtin_cpu_supports("ssse3")) {
    fprintf(stderr, "rs-rearmed: this computer's processor lacks SSSE3, which the game's code uses: Intel's have it "
                    "from the Core 2 on, AMD's from the FX and the 2012 A-series on\n");
    return 1;
  }
#endif
  const char *path = getenv("RC_IMAGE");
  const char *boot = NULL, *run = NULL, *picture = NULL, *keys = NULL, *video = NULL, *samples = NULL;
  int width = 0, height = 0;
  long picture_frame = 1, picture_every = 0;
  int bind_only = 0, init_only = 0, count = 0, survey = 0, frames = 0, no_overrides = 0, preload = 0, hdr_test = 0;
  const char *hdr_file = NULL;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--image") && i + 1 < argc) path = argv[++i];
    else if (!strcmp(argv[i], "--bind-only")) bind_only = 1;
    else if (!strcmp(argv[i], "--init-only")) init_only = 1;
    else if (!strcmp(argv[i], "--count")) count = 1;
    else if (!strcmp(argv[i], "--survey")) survey = 1;
    else if (!strcmp(argv[i], "--no-overrides")) no_overrides = 1;
    else if (!strcmp(argv[i], "--video") && i + 1 < argc) video = argv[++i];
    else if (!strcmp(argv[i], "--video-preload")) preload = 1;
    else if (!strcmp(argv[i], "--video-sound") && i + 1 < argc) samples = argv[++i];
    else if (!strcmp(argv[i], "--hdr-test")) hdr_test = 1;
    else if (!strcmp(argv[i], "--hdr-save") && i + 1 < argc) hdr_file = argv[++i];
    else if (!strcmp(argv[i], "--boot") && i + 1 < argc) boot = argv[++i];
    else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--run") && i + 1 < argc) run = argv[++i];
    else if (!strcmp(argv[i], "--picture") && i + 1 < argc) picture = argv[++i];
    else if (!strcmp(argv[i], "--picture-frame") && i + 1 < argc) picture_frame = atol(argv[++i]);
    else if (!strcmp(argv[i], "--picture-every") && i + 1 < argc) picture_every = atol(argv[++i]);
    else if (!strcmp(argv[i], "--keys") && i + 1 < argc) keys = argv[++i];
    else if (!strcmp(argv[i], "--size") && i + 1 < argc && sscanf(argv[i + 1], "%dx%d", &width, &height) == 2) i++;
    else {
      fprintf(stderr, "usage: %s [--image FILE] [--count] --bind-only | --init-only | --boot DIR [--survey] | --run DIR | "
                      "--video FILE | --hdr-test [--hdr-save FILE]\n", argv[0]);
      return 2;
    }
  }
  if (hdr_test) {  // the HDR test picture: no game, and nothing of it needed (src/hdr_picture.c)
#ifdef RSL_HAVE_SHELL
    rsl_shell_options opt = {NULL, width, height, frames, 0, picture, picture_frame, picture_every, keys};
    int status = rsl_hdr_test_picture(hdr_file, &opt);
    fflush(NULL);
    _exit(status);  // (as below: not exit)
#else
    (void)hdr_file;
    fprintf(stderr, "rs-rearmed: built without the shell: no --hdr-test in this build\n");
    return 2;
#endif
  }
  if (!path || !*path) path = "build/steamless/Rocksmith2014_x64_decrypted";

  // What the project's libraries read from the environment, before any of them loads: the game stays offline (the
  // Steam library's stub mode, as the Mac app sets it; an empty mode would be its "auto"), and the game's own program
  // in the game's folder stands for this one where a library finds the game by the program's place (linux/compat).
  setenv_default("RS_STEAM_MODE", "stub");
  // The port's own folder, laid out as the Mac app's home is (steam/ for the saves): RS_NATIVE_HOME, else
  // rs-rearmed under XDG's data folder.
  char home[2048], dir[2304];
  const char *e = getenv("RS_NATIVE_HOME"), *xdg = getenv("XDG_DATA_HOME"), *user = getenv("HOME");
  if (e && *e) snprintf(home, sizeof home, "%s", e);
  else if (xdg && *xdg == '/') snprintf(home, sizeof home, "%s/rs-rearmed", xdg);
  else snprintf(home, sizeof home, "%s/.local/share/rs-rearmed", user ? user : "");
  snprintf(dir, sizeof dir, "%s/steam", home);
  setenv_default("RS_STEAM_DATA_DIR", dir);
  // The guitar input's settings file, in that folder (the Mac's is in its own; shims/coreaudio/rs_audio_input.h).
  snprintf(dir, sizeof dir, "%s/guitar-input.ini", home);
  setenv_default("RS_AUDIO_INPUT_FILE", dir);
  setenv_default("RS_NATIVE_HOME", home);  // (where the level's "calibration has run" mark is kept)
  // The network guard is in the program (linked, not injected); its log is the Mac's, <home>/logs/netguard.log.
  snprintf(dir, sizeof dir, "%s/logs", home);
  if (make_folders(dir))
    fprintf(stderr, "rs-rearmed: %s could not be made (%s): the network guard's log is this output\n", dir,
            strerror(errno));
  snprintf(dir, sizeof dir, "%s/logs/netguard.log", home);
  rs_netguard_start(dir);
  // And the kernel's part of it, before any library or mod of the game's is loaded: a socket that could leave this
  // machine is refused in this process, also when made without the C library, and in every program it starts.
  int filter = rs_netguard_filter();
  {
    const char *m = getenv("RS_NETGUARD"), *log = getenv("RS_NETGUARD_LOG");
    int log_only = m && !strcmp(m, "log");
    printf("network guard: %s; refusals logged in %s\n", log_only ? "log only (RS_NETGUARD=log), nothing refused" : "on",
           log && *log ? log : dir);
    printf("network guard: the system-call filter %s\n",
           filter ? "could not be set (its log says why): a raw system call and the programs started from here are not "
                    "covered, and no mod is loaded"
           : log_only ? "logs every socket that is not local to the kernel's log, and refuses nothing"
                      : "is on: no socket but a local one (unix, netlink), here and in every program started from here");
  }
#ifdef __ANDROID__
  if (rs_android_guarded(!filter)) filter = 0;  // (without it nothing starts there, but a test build in an emulator)
  if (!bind_only && !init_only && !video && !boot && !run)
    rs_mac_start(&path, &run);  // (the app's own start: no arguments)
#endif
  // The renderer's library on OpenGL (its Metal backend is the Mac's), or on Vulkan for a game in a window where that is
  // chosen (renderer.c), and the Cg library's cache of program pairs out of the Mac's ~/Library.
  const char *renderer = run ? rsl_renderer(home) : "gl";
  setenv("RS_GL_BACKEND", renderer, 1);
  if (!strcmp(renderer, "vulkan")) rsl_renderer_opens();  // (the renderer's library opens it as it is loaded, with the image)
  setenv_default("RS_CG_PAIR_CACHE", "0");
  // The time zone by its file's name, where the environment has none: glibc then keeps what it read, where it would look
  // at the file again (a system call, through the filter) at each localtime and mktime. The song list makes several for
  // each song.
  setenv("TZ", ":/etc/localtime", 0);
  if (boot || run) {
    char exe[4096];
    if (snprintf(exe, sizeof exe, "%s/Rocksmith2014.app/Contents/MacOS/Rocksmith2014", boot ? boot : run) < (int)sizeof exe)
      setenv_default("RS_MAC_EXECUTABLE", exe);
  }

  rsl_info info;
  double t0 = now();
  if (rsl_load(path, count, &info)) return 1;
  double t1 = now();
  printf("image: 0x%llx to 0x%llx, loaded in %.3f s; unwind tables %s\n", (unsigned long long)info.lo,
         (unsigned long long)info.hi, t1 - t0, info.unwind ? "registered" : "not registered");
  // The game's own code needs no change to run; these are the functions the app replaces on every host. A
  // made-up image (the tests') has none of them: only an image of the game's size is patched.
  rsl_direct_image(info.lo, info.hi);
  if (!no_overrides && info.hi - info.lo > 0x1000000) {
    int n = rsl_install_overrides();
    if (n < 0) return 1;
    printf("replaced: %d game functions with native ones (the online services, offline; the audio's three; zlib's, libpng's, "
           "libjpeg's and Lua's; AES; Vorbis; Kiss FFT; the JSON's; the strings; the archives; the busiest "
           "functions; the built-in fixes)\n", n);
    int hooks = rsl_install_hooks();
    rsl_install_edits();  // (the built-in fixes' groups: their constructors ran before the image was there)
    // The mods: every .so of <home>/mods in name order, or RS_MODS_PATH (a folder or one library); RS_LOAD_MODS=0
    // loads none (runtime/rc_mods.c, the Mac app's). Only with the system-call filter in force: a mod is native code,
    // and Learn & Play too loads mods only with its guard in the process. A mod's constructor asks for its hooks now
    // that the image is mapped, from the game's folder, where a mod looks for its settings, and switches its edit
    // groups on, which are written then; the mid points are written after, for the ones that have a hook by then.
    rsl_load_mods(home, run ? run : boot, filter == 0);
    rs_mods_rest();  // the built-in features a mod may stand in for, when no mod was loaded
    rs_feed_start(rc_mods_home());  // RS_FEED: the companion feed (overrides/mods/feed.c), before the mid points
    rc_hook_trace_init();  // RC_HOOK_TRACE, RS_MODS_TIME
    int mids = rsl_install_mids();
    printf("hook points: %d; mid points with a hook: %d", hooks, mids);
    if (rsl_mid_breakpoints()) printf(" (%d by a breakpoint)", rsl_mid_breakpoints());
    printf("\n");
  }
  // The start's writes are done (rc_edit_enable and rc_mid_add_name refuse from here): the game's code is read and
  // run only for the rest of the run, as the Mac's is, and nothing else of its image is run.
  // (On arm64 none of the image is run: its translation is, and its code is read only.)
  int code_pages = rsl_protect_code();
  if (code_pages < 0) printf("the game's code: still writable (the reason is above)\n");
#if defined(__x86_64__)
  else printf("the game's code: %d pages, read and run only; the rest of its image not run\n", code_pages);
#else
  else printf("the game's code: %d pages, read only; none of its image run (its translation is)\n", code_pages);
#endif
  rsl_report_binding(stdout);
  if (bind_only) return 0;
  if (video) {
    int status = rsl_video(video, preload, samples);
    fflush(NULL);
    _exit(status);  // (as below: not exit)
  }
  if (!init_only && !boot && !run) {
    fprintf(stderr, "rs-rearmed: nothing to run: --run GAME starts the game (--boot GAME, --init-only, --bind-only)\n");
    return 2;
  }

  fflush(stdout);
  int ran = rsl_run_initializers(argc, argv, envp);
  printf("%d of %d initializers ran in %.3f s", ran, info.ninits, now() - t1);
  if (info.unwind) printf("; %d of them have a frame description the unwinder finds", rsl_initializers_with_unwind());
  printf("\n");
  if (run) {
#ifdef RSL_HAVE_SHELL
    fflush(stdout);
#ifdef RSL_HAVE_AUDIO
    const char *audio = getenv("RS_AUDIO");  // RS_AUDIO=silent: the game's sound is asked for and dropped
    if (!(audio && !strcmp(audio, "silent"))) rsl_audio_choose();
#endif
    rsl_shell_options opt = {run, width, height, frames, survey, picture, picture_frame, picture_every, keys};
    int status = rsl_shell_run(&opt);
    rsl_renderer_ended();
    if (count) rsl_report_calls(stdout);
    fflush(NULL);
#ifdef __ANDROID__
    if (!status) rs_android_close();  // (its screen ended first, so that the launcher comes, then the process)
    rs_android_fail("The game could not start. Its log says why.");
#endif
    _exit(status);
#else
    (void)picture, (void)picture_frame, (void)picture_every, (void)width, (void)height, (void)keys;
    fprintf(stderr, "rs-rearmed: built without the shell (SDL 3's headers were not there): --run is not in this build\n");
    return 2;
#endif
  }
  if (boot) {
    // GameBootstrap(app_dir, cwd): the game's root, Lua, Rocksmith.ini, the display settings, the file system,
    // the main service. The Mac app calls it from the shell, with the window and its OpenGL context made.
    printf("GameBootstrap, with the game in %s\n", boot);
    fflush(stdout);
    rsl_survey(survey);
#if defined(__x86_64__)
    ((void (*)(const char *, const char *))GAME_AT(game_bootstrap))(boot, boot);
#else
    const uint64_t paths[2] = {(uint64_t)(uintptr_t)boot, (uint64_t)(uintptr_t)boot};
    rcapp_gcall(RC_ADDR_game_bootstrap, 2, paths);
#endif
    printf("GameBootstrap returned: the Lua owner %s, the main service %s\n",
           *(void **)GAME_AT(lua_owner) ? "made" : "not made", *(void **)GAME_AT(main_service) ? "made" : "not made");
    fflush(stdout);
    int quit = 0, f = 0;
#if defined(__x86_64__)
    for (; f < frames && !quit; f++) quit = ((int (*)(void))GAME_AT(game_frame))() & 0xff;
#else
    for (; f < frames && !quit; f++) quit = (int)rcapp_gcall(RC_ADDR_game_frame, 0, NULL) & 0xff;
#endif
    if (frames) printf("GameFrame: %d calls%s\n", f, quit ? ", the last said the engine has shut down" : "");
    rsl_survey(0);
    if (survey) rsl_report_survey(stdout);
  }
  if (count) rsl_report_calls(stdout);
  fflush(NULL);
  _exit(0);  // not exit: the game's own destructors, registered by its initializers, are no part of this run
}
