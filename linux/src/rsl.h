// rsl: the Mac game's image in an x86-64 Linux process, run as it is (docs/linux/DESIGN.md).
//
// The game is an x86-64 program with the calling convention Linux has too, and its code makes no system call of its
// own: everything it wants of a system it asks through 681 imports. rsl_load() maps the decrypted image
// (tools/steamless's output) at its own address and writes an answer into every import's slot:
//
//   - the host's own function or object of that name, where linux/darwin-imports.tsv says `same`;
//   - the Darwin layer's (linux/darwin), where it has one;
//   - one of the project's replacement libraries built for Linux (the Steam library, the renderer, Cg), where the
//     table says `shim` and the library is beside this program;
//   - where the table says `game`, the videos' (the game's 16 imports of its Bink library): the project's libRSBink.so,
//     or, with RS_NATIVE_BINK=0 or without that one, the game's own, RAD's libBink2Macx64.dylib. That is a second
//     Mach-O, which the setup copies beside the image and rsl_load() loads as it loads the image (its imports answered
//     from the same table, linux/bink-imports.tsv having the ones the image lacks), where there is room, rebased;
//   - else an address in a region with no access, one per import, so that the first call or read of it stops the
//     run and names it.
//
// Nothing is translated and nothing in the image is changed: with no slide there is nothing to rebase.
//
// That is x86-64's program (loader.c, patch.c, direct.c). On arm64 the game's code can't run as it is, and the same
// functions below have its translation run in its place (translated.c, docs/linux/ARM64.md): the recompiler's runtime
// maps the image and asks rsl_answer for each import, from the same table; the override modules, the hook points and
// the built-in fixes are in the translation; RAD's library is translated and loaded as the image is, where the build was
// asked for it (RS_BUILD_BINK=1). The rest of the program is the same.
#ifndef RSL_H
#define RSL_H

#include <stdint.h>
#include <stdio.h>

enum { RSL_HOST, RSL_LAYER, RSL_SHIM, RSL_GAME, RSL_NONE };  // who answers an import
enum { RSL_BY_GAME = 1, RSL_BY_BINK = 2 };                      // whose import it is: the image's, RAD's library's

typedef struct {
  const char *library, *symbol;  // `libSystem`, `_pthread_key_create`: as the table writes them
  const char *cls;               // the table's class, or "?" for an import the table lacks
  int how;                       // RSL_HOST, RSL_LAYER, RSL_SHIM, RSL_GAME or RSL_NONE
  int who;                       // RSL_BY_GAME, RSL_BY_BINK or both
  int called;                    // of those, the ones that call it (a lazy pointer) as well as, or instead of, holding
                                 // its address
  uint64_t at;                   // the answer
  uint64_t stub;                 // with counting on: what the lazy pointer holds instead, a few counting instructions
} rsl_import;

typedef struct {
  uint64_t lo, hi;            // the image's addresses
  uint64_t text_lo, text_hi;  // its __TEXT
  int ninits;                 // static initializers (__mod_init_func)
  int unwind;                 // 1: its unwind tables are registered with the host's unwinder
  uint64_t bink_lo, bink_hi;  // RAD's Bink library, where it was loaded; 0 when it was not
  int bink_exports;           // the functions it exports
} rsl_info;

// The end of the line at a start with neither video library (imports.c's no_video): what a player will see, and the way
// out
#define NO_VIDEOS ": the game closes when it opens one, as a lesson does. Install the game again\n"

// 0, or -1 with the reason on stderr. With COUNT_CALLS every call of an import is counted (rsl_import_calls).
int rsl_load(const char *path, int count_calls, rsl_info *info);

// Runs the static initializers in the image's order, each as dyld calls it. Returns how many ran: all of them, as
// one that faults or reaches an import with no answer ends the process (exit status 3 or 4, the reason on stderr).
int rsl_run_initializers(int argc, char **argv, char **envp);
// How many initializers have a frame description the host's unwinder finds: a C++ throw unwinds through those.
int rsl_initializers_with_unwind(void);

// A survey, to see what a part of the game asks for in one run: a call of a function with no answer is noted
// (stderr, once each) and returns 0 instead of ending the run. What the game does after that proves nothing.
void rsl_survey(int on);
void rsl_report_survey(FILE *out);
int rsl_survey_note(const rsl_import *im);  // 1 the first time

// One of the game's videos decoded through the library that plays them, a line for each frame, and its sound's samples
// into the file SAMPLES where one is given (video.c); an exit status.
int rsl_video(const char *file, int preload, const char *samples);

// --- the shell (shell.c, where SDL 3 is there to build with) ---
typedef struct {
  const char *game_dir;   // the game's folder: the Mac depot as Steam downloaded it
  int width, height;      // the window's size; 0: 1280 x 720
  long frames;            // stop after this many; 0: run until the game quits
  int survey;             // rsl_survey for the whole run
  const char *picture;    // save frame number picture_frame there (a PPM file)
  long picture_frame;
  long picture_every;     // or every so many frames, as <picture>.<frame>.ppm
  const char *keys;       // keys typed by a script: "600:return,900:down" (frame:key)
} rsl_shell_options;
int rsl_shell_run(const rsl_shell_options *opt);  // the window, the game's start and its frames; an exit status
// The HDR test picture (hdr_picture.c; HDR itself: hdr.h), to set white and the peak on the screen at hand: Enter writes
// them to the file SAVE (NULL: only says them). Of the options its size, frames, picture and keys. An exit status.
int rsl_hdr_test_picture(const char *save, const rsl_shell_options *opt);
// A mod's colour grade over the shown frame (picture_grade.c); the shell runs it after the overlay, before the swap.
// rs_picture_grade is the call mods make (by dlsym: it is exported, as the overlay's calls are).
int rs_picture_grade(const float *cube, int size);
void rsl_picture_grade_run(int width, int height);
// The cube given since the last look, for a renderer that grades its own picture (vk_window.c): 1 when there was a change;
// *CUBE is the caller's to free, NULL when the grade was taken away.
int rsl_picture_grade_take(float **cube, int *size);
// rs_window_screen is another (shell.c): the game's window starts on the screen that holds the point (x, y) of the
// desktop, in the desktop's own coordinates (pixels on X11; logical pixels on Wayland, and in a Wayland session when
// SDL goes through Xwayland too). A mod asks from its constructor, before the window is made: 1 then, 0 once it is
// (the window stays where it is).
int rs_window_screen(int x, int y);
int rs_window_raise(void);  // the window to the front (sdl_screen.c); 0 when asked for
// The render scale (RS_METAL_SCALE, 1 without it), its frame scaled up to the window's W x H after the game's frame,
// the frame handed to the GPU before the swap, and low-latency presentation after it (upscale.c)
double rsl_render_scale(void);
void rsl_render_fit(double fit, int opengl);  // its part that is RS_RESOLUTION's in full screen (shell.c), 1 without
void rsl_upscale_run(int width, int height);
void rsl_supersample_begin(int width, int height);  // before the game's frame: its 0 at the render size (above 100%)
void rsl_supersample_end(int width, int height);    // after it: scaled down to the window
void rsl_sharpen_run(int width, int height);        // RS_METAL_SHARPEN, after any scaling, before the overlay
// A texture of BW x BH (TEX) drawn into the rectangle R (x and y from the bottom left, w, h) of the window's W x H
// framebuffer 0, with the render scale's filters: up, down or pixel for pixel (Learn & Play's back buffer)
void rsl_fit_run(unsigned tex, int bw, int bh, const int r[4], int width, int height);
// A switch of Adv Display Settings changed as the game runs, the ones the shell's passes and libRSSystemGL take at
// once (RS_METAL_DRAWABLES, RS_METAL_SHARPEN, RS_METAL_MSAA, RS_METAL_ANISO): 1 when taken
int rsl_live_switch(const char *name, const char *value);
void rsl_set_sharpen(const char *value);            // Adv Display Settings' SHARPENING, as the game runs
void rsl_before_swap(int vsync);
void rsl_after_swap(int vsync);
int rsl_low_latency(void);         // RS_METAL_DRAWABLES=2, or as Adv Display Settings has set it since
void rsl_set_low_latency(int on);  // Adv Display Settings' LOW LATENCY, as the game runs
// Exclusive mode (audio_exclusive.c): whether it is asked for (RS_AUDIO_EXCLUSIVE, or Rocksmith.ini's ExclusiveMode)
int rsl_audio_exclusive_wanted(void);
// The Rocksmith.ini it reads ExclusiveMode from, from now on: PATH (NULL or empty: the home's game/Rocksmith.ini, the
// Mac game's). Learn & Play's program names its own, as its settings are its own.
void rsl_audio_exclusive_ini(const char *path);
void *rsl_gl_lib_fn(const char *name);  // a function of libRSSystemGL's, once the renderer's library is loaded, or NULL
int rsl_gl_set_switch(const char *name, const char *value);  // its ANTI-ALIASING and TEXTURE FILTERING (picture_gl.c)
// The same of the Vulkan renderer's, where that draws (vk_window.c): 0 when it doesn't; *TAKEN: the switch is one it takes at once
int rsl_vk_switch(const char *name, const char *value, int *taken);
// A function of one of the project's libraries, by the Mac library's name ("OpenGL") and the function's.
void *rsl_shim_function(const char *library, const char *name);
// The mods' overlay through the renderer's OpenGL calls, which FIND finds, in place of the system's (overlay_gl.c). 0: not all there
int rsl_overlay_through(void *(*find)(const char *name));

// --- the renderer (renderer.c) ---
// Which one this start draws with, as RS_GL_BACKEND has it: "gl" or "vulkan", from the environment, the setting and the crash
// count in HOME.
const char *rsl_renderer(const char *home);
void rsl_renderer_opens(void);  // Vulkan is about to be opened: this session's mark
void rsl_renderer_begun(void);  // the game's window is drawn with it
void rsl_renderer_ended(void);  // and the game ends as it should; or it wasn't, and OpenGL draws

// --- sound: rsl_audio.h (the backends, and the choice of one: rsl_audio_choose) ---

// --- native functions in the place of game functions (patch.c; translated.c on arm64, where the translation has them,
// and these say how many) ---
struct rc_ctx;
// The game function at ADDRESS becomes a jump to NATIVE, an override as rc_ov.h has them. 0, or -1.
int rsl_override(uint64_t address, void (*native)(struct rc_ctx *), const char *name);
// The game function at ADDRESS becomes a jump to NATIVE, a function of the same C type (x86-64's alone). 0, or -1.
int rsl_replace(uint64_t address, const void *native, const char *name);
// The game's libpng, libjpeg and Lua (libraries.c; x86-64's alone), each but the ones a switch leaves the game's own:
// a part of rsl_install_overrides. How many functions, or -1.
int rsl_install_libraries(void);
// The override modules this build has (`online`: the game stays offline; the built-in fixes' replaced
// functions; the libraries). How many functions, or -1.
int rsl_install_overrides(void);
// Of those the game's JSON (overrides/src/json_glue.c), which x86-64's tests put in alone. How many functions, or -1.
int rsl_install_json(void);
// And the game's busiest functions (overrides/src/busy.h), x86-64's alone. How many, or -1.
int rsl_install_busy(void);
// A hook point (rc_hook.h) at the function at ADDRESS, with the index rc_hook.c knows it by. 0, or -1.
int rsl_hook_point(uint64_t address, int index, const char *name);
// Every hook point of the tables. How many were put in.
int rsl_install_hooks(void);
// The image is there: the edit groups (rc_mid.h) the built-in fixes have switched on so far are written, and one switched
// on from here on (a mod's) is written at once. How many groups were.
int rsl_install_edits(void);
// The mid points (rc_mid.h) that have a hook. How many were put in, and how many of those by a breakpoint, where
// no jump can be written (linux/patch-sites.tsv).
int rsl_install_mids(void);
int rsl_mid_breakpoints(void);
// The mods of HOME/mods (or RS_MODS_PATH), loaded from the game's folder GAME (NULL: where the program is):
// between the hook points and the mid points (mods.c, with the runtime's rc_mods.c), and only when GUARDED, the
// network guard's system-call filter in force (else a line says they were not loaded). How many there were to try.
int rsl_load_mods(const char *home, const char *game, int guarded);
// The network guard (tools/ws8/netguard/netguard_linux.c), in the program from its start: its log file (RS_NETGUARD_LOG
// wins) and the line that says it is on. A mod loads only with it there, as on every edition, and with its filter.
void rs_netguard_start(const char *default_log);
// And its system-call filter, from main's start for the process and every program it starts: no socket but a local
// one (unix, netlink), no io_uring. 0, or -1 when it could not be set (said in the guard's log).
int rs_netguard_filter(void);
uint64_t rsl_image_end(void);  // the end of the loaded image (loader.c)
// Once the start's writes are done (the overrides, hook points, the mods' edits and the mid points): the game's code
// read and run only, every other page of a segment the file runs not run (loader.c). How many pages are code, or -1.
int rsl_protect_image(void);
// And the patches' stubs read and run only, a later write of the patch engine made around itself (patch.c). As above.
int rsl_protect_code(void);
void rsl_direct_image(uint64_t lo, uint64_t hi);  // the runtime's variables for where the image is (direct.c)

// --- the imports (imports.c) ---
// With COUNT_CALLS a counting stub in front of each called import's answer: on x86-64 alone (elsewhere a line says so)
void rsl_imports_begin(int count_calls);
rsl_import *rsl_answer(int who, const char *library, const char *symbol, int lazy);  // who: RSL_BY_GAME or _BINK
// The table's name of a library the image links (a dylib's path): `OpenGL` of .../OpenGL.framework/Versions/A/OpenGL,
// `libSystem` of /usr/lib/libSystem.B.dylib. Allocated, kept for the run.
const char *rsl_library_name(const char *path);
void *rsl_bink_symbol(const char *name);         // a function RAD's library exports (loader.c), or NULL
// The name RAD's library has in the table, and the project's in its place (rsl_shim_function); whether that one plays
// the videos: it is beside the program, and RS_NATIVE_BINK isn't 0. RAD's is not loaded then.
#define RSL_BINK "libBink2Macx64"
int rsl_bink_native(void);
void rsl_imports_end(void);                      // the counting stubs become executable
const rsl_import *rsl_import_at(uint64_t addr);  // the unanswered import whose no-access address this is, or NULL
const rsl_import *rsl_imports(int *n);
uint64_t rsl_import_calls(const rsl_import *im);
void rsl_report_binding(FILE *out);
void rsl_report_calls(FILE *out);

#endif
