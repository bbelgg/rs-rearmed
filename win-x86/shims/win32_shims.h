// The Win32 seam of the Learn & Play build: the host side of every import no translated image
// exports (kernel32, user32, ws2_32, ...), found by name.
//
// A shim is an rc_fn: it runs with the arguments at guest esp (no return address: the import
// thunk or the GetProcAddress cell took it) and removes them itself when the function is stdcall
// (every Win32 API but the few cdecl ones, wsprintf and the like).
//
// Each DLL's shims are one w32_dll table (win32_<dll>.c); win32_dispatch.c finds an import
// "dll!name" in them, plus Steam (steam32_import), and serves both the game's rc32_import_call
// and the DLLs' rc32_host_import. GetProcAddress of a DLL the host provides hands out a cell
// that runs the same shim (w32_proc_cell).
#ifndef WIN32_SHIMS_H
#define WIN32_SHIMS_H

#include <stdint.h>
#include <string.h>

#include "rc32.h"
#include "win32_guestobj.h"

typedef struct { const char *name; rc_fn fn; } w32_export;
typedef struct w32_dll {
  const char *dll;            // lower case, with the extension: "kernel32.dll"
  const w32_export *fns;
  int n;
  const struct w32_dll *more;  // the rest of the DLL's shims, from another file (kernel32)
} w32_dll;
#define W32_DLL(var, dllname, table, more) \
  const w32_dll var = {dllname, table, (int)(sizeof table / sizeof table[0]), more}

// --- dispatch (win32_dispatch.c)
// The shim of an import "dll!name" (DLL part without case), or 0.
rc_fn w32_import(const char *import_name);
// Install rc32_host_import and the process-wide hooks; once, before any guest code runs.
void w32_init(void);
// End the process from the game's side: the shader cache saved, the streams flushed, _exit.
_Noreturn void w32_host_exit(int code);
// A guest address that runs fn when the guest calls it (GetProcAddress of a host DLL's function).
uint32_t w32_proc_cell(const char *name, rc_fn fn);

// --- modules (win32_kernel32.c)
// The handle of a DLL the host provides ("user32.dll", "d3d9"), 0 when it provides none of that
// name. A handle is a small block of guest memory with an MZ header, as code may peek at it.
uint32_t w32_host_module(const char *dll);
// The DLL name ("user32.dll") of a host module handle, or 0.
const char *w32_host_module_name(uint32_t h);

// --- the display (win32_user32.c)
// The desktop size the game sees: the host's main screen in points, or in pixels with
// RS_METAL_RETINA=1, at RS_METAL_SCALE's percentage (lp_screen_size, win-x86/app/lp_window.m);
// RS_D3D9_DISPLAY=WxH overrides.
void w32_display_size(int32_t *w, int32_t *h);
// The host resized window h's client area to w x ht pixels (GetClientRect then has it).
void w32_window_size(uint32_t h, int w, int ht);
// The top of the game's message loop (PeekMessage): win32_overrides.c's, a weak no-op without it.
void w32_pump(rc_ctx *c);

// --- input (win32_input.c): from the host window (win-x86/app/lp_window.m) to the game
void w32_input_key(int mac_keycode, int down, uint32_t ch);
void w32_input_mouse_move(int32_t x, int32_t y, int32_t dx, int32_t dy);  // client pixels
void w32_input_mouse_wheel(int32_t delta);
void w32_input_mouse_button(int button, int down);
void w32_input_release_all(void);  // focus lost: every key and button up
void w32_input_focus(int active);  // the window gained or lost the keyboard
void w32_user_focus(int active);   // win32_user32.c: WM_ACTIVATEAPP, WM_ACTIVATE
void w32_input_view_height(int32_t h);  // the back buffer's: input_sink has the Mac's y, from the bottom
void w32_input_frame(void);  // the game thread, once a frame: what the mods' input_sink and set_app_focus hold back
void w32_input_script(void);  // LP_INPUT_SCRIPT
void w32_input_script_end(void);  // before the process ends: the log whole, where the script reads it
int w32_mode_is_cable(int player, int is, int mode);  // the hook point input_mode_is_cable (win32_input.c)
void w32_input_keyboard_state(uint32_t g, uint32_t cb);
void w32_input_mouse_state(uint32_t g, uint32_t cb);
uint32_t w32_input_events(int mouse, uint32_t dst, uint32_t cb, uint32_t n, uint32_t flags);
uint32_t w32_input_vk(uint32_t vk, int async);
void w32_input_keyboard_vk(uint32_t g);
void w32_input_cursor(int32_t *x, int32_t *y);

// --- paths (win32_kernel32.c)
// The host path of a Windows path the guest names: "C:\Rocksmith2014\..." (the game folder, also
// the starting current directory) maps into LP_GAME_DIR, every other drive path into
// LP_USER_DIR/<drive letter>/...; relative paths are taken from the current directory. A host
// path (starting with '/') is kept, without its "." and ".." parts, when it is inside the game
// folder, LP_USER_DIR or a folder w32_host_root named (the Steam shim hands those out); any other
// is the Windows path from the current drive's root. Returns host.
char *w32_path(const char *win, char *host, size_t n);
// A host folder the guest was handed and may use by its host path, with everything in it.
void w32_host_root(const char *dir);
// The Windows path of the game's own folder, "C:\Rocksmith2014" (no trailing separator).
const char *w32_game_dir_win(void);

// The k-th variable of the guest's environment, "NAME=value", or 0 past the last (win32_kernel32.c)
const char *w32_env_nth(int k);

// --- strings
// The host's strings and names of files are UTF-8, and a byte in them that isn't a part of any is one of U+DC80 to
// U+DCFF in UTF-16. MultiByteToWideChar and WideCharToMultiByte have that too, as a code page of this layer's own: Wine's
// C runtime converts the names it is given with it (win-x86/crt/wine). 65001, UTF-8, is as Windows has it.
#define W32_CP_NAMES 0x1fde9u
// UTF-16 guest string -> UTF-8 host buffer (n bytes, NUL-terminated). Returns out.
char *w32_wstr(uint32_t g, char *out, size_t n);
// UTF-8 -> UTF-16 into guest memory at g (cap code units, NUL-terminated when it fits); returns
// the code units written, not counting the NUL.
uint32_t w32_put_wstr(uint32_t g, uint32_t cap, const char *s);

// --- the guest's heap (win32_heap.c)
// One for kernel32's Heap*, Global* and Local*, ole32's and oleaut32's, and msvcr100's malloc and operator new: a block
// from any of them is any other's too.
uint32_t w32_heap_get(uint32_t size, int zero);  // 16-aligned; 0 when there is no more. zero: it is promised to be zeros
uint32_t w32_heap_alloc(uint32_t size);          // zeros
// p with size bytes, moved if it must be (not when in_place; 0 then): what it had, and after that as w32_heap_get gives it
uint32_t w32_heap_realloc(uint32_t p, uint32_t size, int in_place, int zero);
int w32_heap_free(uint32_t p);       // 0 when p is no block of the heap
uint32_t w32_heap_size(uint32_t p);  // as asked for; 0xffffffff when p is no block of the heap
// of the word before a block, for a crash's report: in use, given back, or "" (none of the heap's)
const char *w32_heap_said(uint32_t tag);
uint64_t w32_heap_taken(void);       // the bytes of the arena it has taken
// the one before it (win32_heap_old.c), which the functions above hand everything to with LP_HEAP=old
uint32_t w32_heap_old_alloc(uint32_t size);
uint32_t w32_heap_old_realloc(uint32_t p, uint32_t size, int in_place);
int w32_heap_old_free(uint32_t p);
uint32_t w32_heap_old_size(uint32_t p);

// --- argument helpers
static inline uint32_t w32_arg(rc_ctx *c, int k) { return w32_rd32((uint32_t)(c->r[4] + 4 * (uint32_t)k)); }
// eax = v; a stdcall shim removes its n argument words
static inline void w32_ret(rc_ctx *c, uint32_t v, int n) { c->r[0] = v; c->r[4] = (uint32_t)(c->r[4] + 4 * (uint32_t)n); }
static inline uint32_t *w32_teb(rc_ctx *c, uint32_t off) { return (uint32_t *)RC32_H(c->fs + off); }
static inline void w32_set_error(rc_ctx *c, uint32_t e) { *w32_teb(c, RC32_TEB_LASTERR) = e; }
static inline const char *w32_cstr(uint32_t g) { return g ? (const char *)RC32_H(g) : 0; }

// Windows error codes the shims use
#define W32_ERROR_FILE_NOT_FOUND 2
#define W32_ERROR_PATH_NOT_FOUND 3
#define W32_ERROR_ACCESS_DENIED 5
#define W32_ERROR_INVALID_HANDLE 6
#define W32_ERROR_NOT_ENOUGH_MEMORY 8
#define W32_ERROR_NO_MORE_FILES 18
#define W32_ERROR_NOT_SUPPORTED 50
#define W32_ERROR_FILE_EXISTS 80
#define W32_ERROR_INVALID_PARAMETER 87
#define W32_ERROR_INSUFFICIENT_BUFFER 122
#define W32_ERROR_MOD_NOT_FOUND 126
#define W32_ERROR_PROC_NOT_FOUND 127
#define W32_ERROR_ALREADY_EXISTS 183
#define W32_ERROR_ENVVAR_NOT_FOUND 203
#define W32_ERROR_NO_MORE_ITEMS 259
#define W32_ERROR_DEVICE_NOT_CONNECTED 1167
#define W32_ERROR_CLASS_ALREADY_EXISTS 1410

// Native overrides of msvcr100's math exports (win32_crtmath.c): _CIpow & co., ceil, floor, ...
// Registers them with rc32_override_add; call before rc32_images_bind. LP_NATIVE_MATH=0 leaves
// them out (the translated CRT runs). Returns how many it registered. w32_crtmath_fn: one of
// them by export name, 0 when it has none (tests).
int w32_crtmath_register(void);
// The same answers, and errno with them, for native code in the place of a function that asks for them (win32_detect.c)
double w32_crt_sqrt(rc_ctx *c, double x);
double w32_crt_cos(rc_ctx *c, double x);
double w32_crt_floor(rc_ctx *c, double x);
int w32_crtmem_register(void);   // memcpy, memmove, memset, memcpy_s; LP_NATIVE_MEM=0 leaves them out
int w32_crtheap_register(void);  // malloc, new, _aligned_malloc and their like (win32_crtheap.c); LP_NATIVE_HEAP=0 leaves them out
// _vsnprintf, _snprintf, vsprintf, sprintf, _vscprintf, _scprintf (win32_crtfmt.c), with msvcr100's translated tree for
// what they leave to the CRT; LP_NATIVE_FMT=0 leaves them out
int w32_crtfmt_register(const rc32_module *msvcr100);
int w32_crteh_register(void);    // C++ exceptions, __except, setjmp, dynamic_cast (win32_crteh.c); LP_NATIVE_EH=0 leaves them out
// strings, characters, numbers from text, the calendar, sorting (win32_crt.c and win32_crtstr.c, num, time, misc);
// LP_NATIVE_CRT=0 leaves them out, =check runs both and compares
int w32_crt_register(const rc32_module *msvcr100);
// the start-up: _initterm, getenv, _lock, _beginthreadex and more (win32_crtstart.c); after w32_crt_register, and as the
// guest's memory is there. LP_NATIVE_START=0 leaves them out, =check asks the translated ones beside
int w32_crtstart_register(const rc32_module *msvcr100);
// fopen, fread, fprintf, _stat64 and their like (win32_crtfile.c); LP_NATIVE_FILES=0 leaves them out, =check runs both where
// a call can be made twice. w32_crtfile_flush: what the streams still have to write, at the process's end
int w32_crtfile_register(const rc32_module *msvcr100);
void w32_crtfile_flush(void);
rc_fn w32_crtmath_fn(const char *name);
// msvcp100's: the streams' base classes and the rest of what the game takes from it (win32_crtstream.c);
// LP_NATIVE_STREAMS=0 leaves them out
int w32_crtstream_register(void);
// The same texts for the built-in fixes that make them natively (win32_json.c): each -1 when the CRT is to make it
int w32_crt_plain(void);  // 1: the formatting is native, in the "C" locale
int w32_crt_format(char *t, size_t n, uint32_t fmt, uint32_t ap);  // no terminating 0; its length, up to n
int w32_crt_fixed6(double x, char *t);                             // "%f", up to 1001 characters

// 1 when the videos can be played natively (win32_bink.c): libRSBink is beside the program. The game's bink2w32 imports are
// this seam's where the DLL isn't mapped (native_bink in lp_main.c)
int w32_bink_native(void);

// Debug output (LP_LOG): 0 quiet, 1 first call of each import, 2 every call
extern int w32_log;

// Frame-time log (win32_frame.c, LP_FRAME_LOG=MS): a frame longer than MS ms is logged with the
// events of its time. lp_frame_event(kind, ns, amount): one event (amount 0 counts 1) that took
// ns; lp_frame_present at the start of each Present. LP_FRAME_ON() guards the timing calls;
// LP_FRAME_CALLS() the timing of each import call: LP_FRAME_CALLS=1, where reading the clock is cheap.
enum {
  LPF_PROGRAM, LPF_SHADER, LPF_TEXTURE, LPF_UPLOAD, LPF_BUFFER, LPF_FILE_READ, LPF_FILE_OPEN, LPF_WAIT,
  LPF_SLEEP, LPF_LOCK, LPF_IMPORT, LPF_LOOKUP_MISS, LPF_RAISE, LPF_PRESENT, LPF_DRAW, LPF_ALLOC, LPF_KINDS
};
extern int lp_frame_on;  // -1 until first used
extern int lp_frame_calls;
void lp_frame_event(int kind, uint64_t ns, uint64_t amount);
void lp_frame_present(void);
void lp_frame_call(const char *name, uint64_t ns);  // one call (COM method, import) that took ns
uint64_t lp_frame_now(void);
#define LP_FRAME_ON() (lp_frame_on != 0)
#define LP_FRAME_CALLS() (lp_frame_calls != 0)

// EnterCriticalSection and LeaveCriticalSection of the guest's section at cs
void w32_cs_enter(rc_ctx *c, uint32_t cs);
int w32_cs_try(rc_ctx *c, uint32_t cs);  // entered, or 0 when another thread is in it
void w32_cs_leave(uint32_t cs);
extern __thread uint32_t w32_cs_last;  // the last one the calling thread entered
void w32_cs_init(uint32_t cs);  // InitializeCriticalSection, DeleteCriticalSection
void w32_cs_delete(uint32_t cs);

// Events from host code (win32_kernel32.c), for host threads that stand in for a Windows driver
// (the CoreAudio I/O thread of the WASAPI face, win-x86/shims/audio): SetEvent / ResetEvent /
// PulseEvent on a guest event HANDLE from any thread, without a guest context. 1 when handle is an
// event.
// Safe on a real-time thread in the sense SetEvent is: two short mutex sections, no allocation.
int w32_event_signal(uint32_t handle);
int w32_event_reset(uint32_t handle);
int w32_event_pulse(uint32_t handle);
// WaitForMultipleObjects on host values (events; other handles count as signalled).
uint32_t w32_wait_multiple(uint32_t n, const uint32_t *handles, int all, uint32_t timeout);
// A thread that sleeps between its looks at something has its sleeps ended by who knows better when to look again: from
// this call on each wait of the calling thread with a timeout of 1 to 50 ms has the end UNTIL gives it in place of its
// own (both on CLOCK_MONOTONIC, in ns, as NOW is), called as the wait begins. It ends as at its timeout. NULL: no longer.
typedef uint64_t (*w32_wait_end)(void *arg, uint64_t now, uint64_t end);
void w32_wait_until(w32_wait_end until, void *arg);
#ifdef __linux__
// Before a Win32 wait blocks: on Linux the D3D9 layer's OpenGL context is current on one thread at a time, and a
// thread that holds it outside the device lets it go (linux/lp/d3d9_ctx_egl.c), so the thread it waits for can use
// the device. W32_PARK_BLOCK for a wait that blocks (a wait still blocking after 2 ms, a contended critical section,
// GetMessage's poll, Sleep(n >= 1)); W32_PARK_YIELD for Sleep(0) and SwitchToThread, which let it go only when another
// thread wants it. A no-op without the D3D9 layer (win32_ksync.c's weak one).
enum { W32_PARK_BLOCK, W32_PARK_YIELD };
void w32_ctx_park(int how);
#endif

#endif
