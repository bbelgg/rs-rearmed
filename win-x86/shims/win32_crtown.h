// Our own pair of C runtime DLLs (win32_crtown.c), and C++'s part of it (win32_crtcpp.c): what the two files share, and
// what the native functions ask of them.
#ifndef WIN32_CRTOWN_H
#define WIN32_CRTOWN_H

#include <stdint.h>

#include "rc32.h"

// A name of one of the DLLs: a function (entered as an export is, the return address at the guest's esp), or `size` bytes
// of data. One that begins with '!' is no export: a function that only our own tables lead to
typedef struct { const char *name; rc_fn fn; uint32_t size; } w32_own_row;

extern rc32_module w32_own_msvcr100, w32_own_msvcp100;
// The pair put into memory, before the native functions are registered. next_to: under names of its own, beside another
// pair, for the tests. 0: it can't be
int w32_crtown_add(int next_to);
extern int w32_crt_own;  // 1: the program's pair is this one

uint32_t w32_own_at(const char *name);       // where a function or its data is
rc_fn w32_own_fn(const char *name);          // the function itself, or 0
uint32_t w32_own_room(int cpp, uint32_t n);  // n zeros of msvcr100's image, or of msvcp100's, for good

void w32_own_back(rc_ctx *c, uint32_t v);  // a cdecl function's result and return
uint32_t w32_own_api(rc_ctx *c, const char *name, int n, ...);  // a function of the Windows layer, "kernel32.dll!Name"
// A parameter that a function refuses: the invalid parameter handler, or the program's end. w32_own_refuse: errno before
// it, and v after it
void w32_own_refused(rc_ctx *c, const char *what);
uint32_t w32_own_refuse(rc_ctx *c, const char *what, int e, uint32_t v);

// What a native function leaves to "the translated export", for our own pair: each file of native functions has a list of
// such ones beside them. W32_LEFT(name) { ... }: entered as the export is, and it returns itself (w32_own_back)
#define W32_LEFT(name) static void l_##name(rc_ctx *c)
#define W32_LEFT_REFUSES(name, e, v) W32_LEFT(name) { w32_own_back(c, w32_own_refuse(c, #name, e, v)); }
#define W32_LEFT_ROW(name) {#name, l_##name, 0},
void w32_own_split(const char *path, const uint32_t to[4], const uint32_t room[4]);  // win32_crtmisc.c
extern const w32_own_row w32_own_time[], w32_own_num[], w32_own_fmt[], w32_own_file[];

// --- win32_crtcpp.c
extern const w32_own_row w32_own_cpp_r[], w32_own_cpp_p[];
void w32_own_cpp_data(void);
enum { W32_OWN_EXCEPTION, W32_OWN_BAD_ALLOC, W32_OWN_BAD_CAST, W32_OWN_BAD_TYPEID, W32_OWN_NON_RTTI, W32_OWN_LENGTH_ERROR,
       W32_OWN_OUT_OF_RANGE, W32_OWN_FAILURE, W32_OWN_CLASSES };
_Noreturn void w32_own_throw(rc_ctx *c, int which, const char *text);     // throw, with what() the text
_Noreturn void w32_own_throw_at(rc_ctx *c, int which, uint32_t text);     // the same of a text of the guest's
_Noreturn void w32_own_rethrow(rc_ctx *c);                                // throw;
// What the constructors of msvcp100's streams write, and the locks of _Lockit (win32_crtstream.c, K)
typedef struct {
  uint32_t vt_streambuf, vt_ios, vt_ostream, vt_iostream, vb_ostream, vb_in, vb_out, locale, lock[4], setw;
} w32_own_streams;
void w32_own_streams_get(w32_own_streams *s);
// The name for people of a decorated type (".?AVexception@std@@", "class std::exception"), up to n bytes of it
void w32_own_undecorate(const char *name, char *out, size_t n);

#endif
