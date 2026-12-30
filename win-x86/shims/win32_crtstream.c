// msvcp100's 48 exports that the game imports, native: the base classes of its character streams, and a few small ones
// (docs/windows/DESIGN.md, "Libraries"). Bound as msvcr100's functions are (win32_crtmath.c, rc32_override_add).
//
// The game has the stream templates compiled in: its own string buffer, its << of a text. From msvcp100 it takes
// basic_streambuf, basic_ios, basic_ostream, basic_istream and basic_iostream, whose objects are therefore laid out as
// Visual C++'s compiler and the pair's constructors lay them (the 32-bit words, read off what the constructors write;
// Microsoft's msvcp100 and Wine's write the same):
//   streambuf  0 its table, 4 its lock, 8 c 18 1c the get and put areas' starts and next characters, 10 14 20 24 where
//              those are (a file buffer has them in its FILE), 28 2c what is left of each, 30 34 where those are,
//              38 its locale
//   ios        0 its table, 8 a standard stream's number, c state, 10 exceptions(), 14 flags, 18 precision, 20 width
//              (64 bits each), 28 2c the lists of its words and callbacks, 30 its locale, 38 the streambuf, 3c the
//              stream that is tied to it, 40 the character to fill with
//   ostream    0 its table of virtual bases; the ios where that says
//   iostream   an istream (0 its table, 8 gcount, 64 bits), an ostream at 10, one ios
// The calls go through the objects' own tables (_Lock, overflow, xsputn, ...), in the order of the original's: a slot
// may be the game's, or the pair's own streams' (its cout is made of these classes too, and may be handed to these
// functions).
//
// What isn't exported (the tables that the constructors write, the locale that a new stream has, the locks of _Lockit)
// is learned: the pair's own functions run once on an object of this file's, which is then looked at (learn). So
// nothing here depends on which pair it is, and an object made here is one of the pair's: its translated code can take
// it over at any time, and take it apart, and the other way round.
//
// That is also the way out. A call that needs what isn't here goes to the translated export as it came, before anything
// of it was done: a stream that is to throw (exceptions()), one with another locale than the pair gives new ones,
// callbacks, hexadecimal floats and doubles of many digits, and every call once the program sets another locale.
//
// Our own pair (win32_crtown.c, win32_crtcpp.c) has no other code to go to: with it nothing is learned, as win32_crtcpp.c
// has made the tables, every stream is `plain`, and one that is to throw does so here (add_state).
//
// An exception in a virtual function (a string buffer that can't grow) sets badbit and goes no further, as the
// originals have it: guarded() takes it, by a frame of its own on the guest's chain of handlers.
//
// The data the game takes from msvcp100 stay the pair's, being data: _BADOFF, a 64-bit -1, and the tables of basic_ios
// and basic_ostream: the addresses of their destructors, for a class of the game's while it is made and taken apart.
//
// LP_NATIVE_STREAMS=0: msvcp100's run translated; =check: what can be made both ways is, and compared. On Apple's
// systems they do so until somebody has run these there: LP_NATIVE_STREAMS=1 turns them on.
#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c
void rc32_unwind(rc_ctx *c, uint32_t target_frame, uint32_t record, uint32_t retval);

#define ld w32_rd32
#define st w32_wr32
enum { EOFBIT = 1, FAILBIT = 2, BADBIT = 4, STATE = 0x17 };
enum { SKIPWS = 1, UNITBUF = 2, UPPER = 4, SHOWBASE = 8, SHOWPOINT = 0x10, SHOWPOS = 0x20, LEFT = 0x40,
       INTERNAL = 0x100, ADJUST = 0x1c0, DEC = 0x200, OCT = 0x400, HEX = 0x800, BASE = 0xe00, SCIENTIFIC = 0x1000,
       FIXED = 0x2000 };
enum { V_LOCK = 1, V_UNLOCK, V_OVERFLOW, V_PBACKFAIL, V_SHOWMANYC, V_UNDERFLOW, V_UFLOW, V_XSGETN, V_XSPUTN,
       V_SEEKOFF, V_SEEKPOS, V_SETBUF, V_SYNC, V_IMBUE };
enum { SB_LOCK = 4, SB_GNEXT = 0x20, SB_PNEXT = 0x24, SB_GLEFT = 0x30, SB_PLEFT = 0x34, SB_LOCALE = 0x38 };
enum { IOS_NUMBER = 8, IOS_STATE = 0xc, IOS_EXCEPT = 0x10, IOS_FLAGS = 0x14, IOS_PRECISION = 0x18, IOS_WIDTH = 0x20,
       IOS_WORDS = 0x28, IOS_CALLS = 0x2c, IOS_LOCALE = 0x30, IOS_BUFFER = 0x38, IOS_TIE = 0x3c, IOS_FILL = 0x40 };
#define NONE 0xffffffffu  // the end of file, of an int

#define C8 "?$char_traits@D@std@@@std@@"
#define SB "?$basic_streambuf@DU" C8
#define IOS "?$basic_ios@DU" C8
#define OS "?$basic_ostream@DU" C8
#define IS "?$basic_istream@DU" C8
#define ISOS "?$basic_iostream@DU" C8
#define A_SB "PAV?$basic_streambuf@DU?$char_traits@D@std@@@1@"

// FN(id, "export") { ... }: 1 when it has answered (done), 0 when the export is to. The arguments are A(k), above the
// return address; `this` is in ecx, and a member function takes its arguments with it
typedef struct { const char *name; rc_fn entry, own; } stream_fn;
static int checking;  // LP_NATIVE_STREAMS=check
static int checked(rc_ctx *c, stream_fn *f, int (*native)(rc_ctx *c));
static void translated(rc_ctx *c, stream_fn *f) {
  rc_fn fn = __atomic_load_n(&f->own, __ATOMIC_ACQUIRE);
  if (!fn) {
    fn = rc32_image_translated("msvcp100.dll", f->name);
    if (!fn) rc_fail("w32: a translated msvcp100 export is missing", 0);
    __atomic_store_n(&f->own, fn, __ATOMIC_RELEASE);
  }
  fn(c);
}
#define FN(id, name)                                  \
  static int n_##id(rc_ctx *c);                       \
  static void x_##id(rc_ctx *c);                      \
  static stream_fn f_##id = {name, x_##id, 0};        \
  static void x_##id(rc_ctx *c) {                     \
    if (__builtin_expect(checking, 0) && checked(c, &f_##id, n_##id)) return; \
    W32_CRT_IN();                                     \
    if (__builtin_expect(n_##id(c), 1)) {             \
      W32_CRT_OUT();                                  \
      return;                                         \
    }                                                 \
    translated(c, &f_##id);                           \
  }                                                   \
  static int n_##id(rc_ctx *c)

static inline uint32_t self(rc_ctx *c) { return (uint32_t)c->r[1]; }
static inline int done(rc_ctx *c, uint32_t v, int n) {  // the export's `ret 4n`
  c->r[0] = v;
  memcpy(&c->ret_to, RC32_H((uint32_t)c->r[4]), 4);
  c->r[4] = (uint32_t)(c->r[4] + 4 + 4 * (uint32_t)n);
  return 1;
}
static inline int done64(rc_ctx *c, int64_t v, int n) {
  c->r[2] = (uint32_t)((uint64_t)v >> 32);
  return done(c, (uint32_t)v, n);
}
static inline int64_t ld64(uint32_t g) { int64_t v; memcpy(&v, RC32_H(g), 8); return v; }
static uint32_t vcall(rc_ctx *c, uint32_t o, int slot, const uint32_t *a, int n, uint32_t *hi) {
  return rc32_call(c, ld(ld(o) + 4 * (uint32_t)slot), a, n, o, 0, hi);
}
static uint32_t crt_export(const char *name) { return rc32_image_export(rc32_image_base("msvcr100.dll"), name); }

static inline uint32_t ios_of(uint32_t s) { return s + ld(ld(s) + 4); }  // a stream's

// --- what a virtual function throws --------------------------------------------------------------------------------
// guarded(c, fn, arg, sb): fn runs under a frame on the guest's chain of handlers, as a try block's function has
// one. 0: it has run; 1: it threw a C++ exception, which is caught, its object destroyed. An exception of another
// kind goes on to who takes it. passing(): so does every exception; a C++ one unlocks sb on its way past, as the
// original's sentry does (another kind leaves it locked there too)
typedef struct { rc_ctx *c; uint32_t frame, sb; int catches; uint32_t object[3], type, io; } guard;  // (and what it caught)
static uint32_t catcher;  // the handler's address for the guest
static uint64_t on_exception(rc_ctx *c, uint32_t unused, const uint32_t *a) {  // (record, frame, context, ...)
  uint32_t rec = a[0], frame = a[1];
  guard *g;
  memcpy(&g, RC32_H(frame + 8), sizeof g);
  if (ld(rec + 4) & 6) {  // unwinding: a frame above has taken it
    if (g->io && ld(rec) == 0xe06d7363u) st(g->io + IOS_STATE, ld(g->io + IOS_STATE) | BADBIT);
    if (g->sb && ld(rec) == 0xe06d7363u) vcall(c, g->sb, V_UNLOCK, 0, 0, 0);
    return 1;
  }
  uint32_t object = ld(rec + 24), type = ld(rec + 28);
  if (!g->catches || ld(rec) != 0xe06d7363u || ld(rec + 16) < 3) return 1;
  g->type = type;
  if (object) memcpy(g->object, RC32_H(object), sizeof g->object);
  rc32_unwind(c, frame, rec, 0);
  if (object && type && ld(type + 4))  // (a `throw;` has none with it)
    rc32_call(c, ld(type + 4), 0, 0, object, 0, 0);
  c->r[4] = frame;
  rc32_resume(c, catcher);
}
static int under(rc_ctx *c, void (*fn)(rc_ctx *c, void *arg), void *arg, uint32_t sb, int catches, guard *caught,
                 uint32_t io) {
  uint32_t esp = (uint32_t)c->r[4], head = ld(c->fs + RC32_TEB_SEH);
  uint64_t keep[8];
  memcpy(keep, c->r, sizeof keep);
  guard g = {c, (esp - 32) & ~15u, sb, catches, {0}, 0, io}, *gp = &g;
  st(g.frame, head);
  st(g.frame + 4, catcher);
  memcpy(RC32_H(g.frame + 8), &gp, sizeof gp);
  c->r[4] = g.frame;
  st(c->fs + RC32_TEB_SEH, g.frame);
  rc32_resume_rec *r = rc32_resume_enter(c, catcher, &catcher, 1);
  volatile int threw = 0;
  if (_setjmp(*(jmp_buf *)rc32_resume_jb(r))) threw = 1;
  else fn(c, arg);
  rc32_resume_leave(c, r);
  st(c->fs + RC32_TEB_SEH, head);
  memcpy(c->r, keep, sizeof keep);
  if (caught) *caught = g;
  return threw;
}
int w32_guest_try(rc_ctx *c, void (*fn)(rc_ctx *c, void *arg), void *arg, uint32_t sb);  // (stream_probe.c has it too)
int w32_guest_try(rc_ctx *c, void (*fn)(rc_ctx *c, void *arg), void *arg, uint32_t sb) {
  return under(c, fn, arg, sb, 1, 0, 0);
}
// guarded, for a use of the stream io: with our own pair, one that is to throw for badbit lets the exception go on, badbit
// set and the buffer unlocked
static int guarded(rc_ctx *c, void (*fn)(rc_ctx *c, void *arg), void *arg, uint32_t sb, uint32_t io) {
  if (!w32_crt_own || !(ld(io + IOS_EXCEPT) & BADBIT)) return under(c, fn, arg, sb, 1, 0, 0);
  return under(c, fn, arg, sb, 0, 0, io);
}
static void passing(rc_ctx *c, void (*fn)(rc_ctx *c, void *arg), void *arg, uint32_t sb) {
  under(c, fn, arg, sb, 0, 0, 0);
}

// --- what the pair makes -------------------------------------------------------------------------------------------
static struct {
  int state;  // 0 not looked yet, 1 known, 2 not as expected: the exports are to run
  uint32_t vt_streambuf, vt_ios, vt_ostream, vt_iostream, vb_ostream, vb_in, vb_out;  // written by the constructors
  uint32_t end_streambuf, end_ios, end_iostream;  // left by the destructors
  uint32_t locale;  // what a new stream's locale is: an object with a count of its users at 4
  uint32_t lock[4];  // _Lockit's critical sections
  uint32_t setw;     // the function that setw's answer names
  uint32_t fn[10];   // the exports of basic_streambuf that a table may have, by their place in it (own_slot)
} K;
static pthread_mutex_t learning = PTHREAD_MUTEX_INITIALIZER;
static __thread int looking;  // this thread is at it: what the pair's functions call meanwhile is the pair's

static uint32_t own(rc_ctx *c, stream_fn *f, uint32_t o, const uint32_t *a, int n) {  // a member's translated export
  uint32_t esp = (uint32_t)c->r[4], sp = esp - 4 * (uint32_t)n - 4;
  memcpy(RC32_H(sp + 4), a, 4 * (size_t)n);
  st(sp, 0xfffffff0u);
  c->r[1] = o;
  c->r[4] = sp;
  translated(c, f);
  c->r[4] = esp;
  return (uint32_t)c->r[0];
}
static stream_fn f_sb_ctor, f_sb_dtor, f_ios_ctor, f_ios_dtor, f_os_ctor, f_ios2_ctor, f_ios2_dtor, f_lockit,
    f_lockit_end, f_setw, f_sb_lock, f_sb_unlock, f_sb_xsgetn, f_sb_xsputn;
// The critical section of the pair's image that this thread has entered once more in _Lockit(id): {.., .., count,
// owner}
static uint32_t lock_of(rc_ctx *c, uint32_t id, uint32_t scratch) {
  uint32_t base = rc32_image_base("msvcp100.dll"), size = ld(base + ld(base + 0x3c) + 0x50);
  uint32_t me = ld(c->fs + 0x24), at = 0;
  int n = 0;
  own(c, &f_lockit, scratch, &id, 1);
  uint32_t found[8], had[8];
  for (uint32_t p = base + 0x1000; p + 24 <= base + size && n < 8; p += 4)
    if (ld(p + 12) == me && ld(p + 8) - 1 < 1000 && ld(p)) found[n] = p, had[n++] = ld(p + 8);
  own(c, &f_lockit_end, scratch, 0, 0);
  for (int k = 0; k < n; k++)
    if (ld(found[k] + 8) == had[k] - 1) {
      if (at) return 0;
      at = found[k];
    }
  return at;
}
// The table that a destructor leaves in the object, or 0 when it leaves what was there
static uint32_t end(rc_ctx *c, stream_fn *f, uint32_t o) {
  st(o, 0);
  own(c, f, o, 0, 0);
  return ld(o);
}
static void slots_seen(void) {
  stream_fn *const slots[4] = {&f_sb_lock, &f_sb_unlock, &f_sb_xsgetn, &f_sb_xsputn};
  static const int place[4] = {V_LOCK, V_UNLOCK, V_XSGETN, V_XSPUTN};
  for (int k = 0; k < 4; k++) K.fn[place[k]] = rc32_image_export(rc32_image_base("msvcp100.dll"), slots[k]->name);
}
static int look(rc_ctx *c) {
  uint32_t sb = w32_heap_alloc(0x40), o = w32_heap_alloc(0x80), io = o + 0x18, a[3] = {sb, 1, 1};
  if (!sb || !o) return 2;
  own(c, &f_sb_ctor, sb, 0, 0);
  K.vt_streambuf = ld(sb);
  K.locale = ld(ld(sb + SB_LOCALE));
  own(c, &f_ios2_ctor, o, a, 2);
  K.vb_in = ld(o), K.vb_out = ld(o + 0x10), K.vt_iostream = ld(io);
  slots_seen();
  int ok = ld(K.vb_in + 4) == 0x18 && ld(K.vb_out + 4) == 8 && ld(io + IOS_FLAGS) == (SKIPWS | DEC) &&
           ld(io + IOS_BUFFER) == sb && ld(ld(io + IOS_LOCALE)) == K.locale && w32_heap_size(ld(sb + SB_LOCK)) == 24;
  if (!ok) return 2;
  K.end_iostream = end(c, &f_ios2_dtor, io);
  K.end_ios = end(c, &f_ios_dtor, io);
  a[1] = 0;
  own(c, &f_os_ctor, o, a, 3);
  K.vb_ostream = ld(o), K.vt_ostream = ld(o + 8);
  ok = ld(K.vb_ostream + 4) == 8;
  own(c, &f_ios_dtor, o + 8, 0, 0);
  own(c, &f_ios_ctor, o, 0, 0);
  K.vt_ios = ld(o);
  K.end_streambuf = end(c, &f_sb_dtor, sb);
  for (uint32_t k = 0; k < 4; k++) ok &= (K.lock[k] = lock_of(c, k, o)) != 0;
  a[0] = o, a[1] = 0;
  own(c, &f_setw, 0, a, 3);
  K.setw = ld(o);
  w32_heap_free(sb), w32_heap_free(o);
  return ok ? 1 : 2;
}
static int given(void) {  // our own pair's
  w32_own_streams t;
  w32_own_streams_get(&t);
  K.vt_streambuf = t.vt_streambuf, K.vt_ios = t.vt_ios, K.vt_ostream = t.vt_ostream, K.vt_iostream = t.vt_iostream;
  K.vb_ostream = t.vb_ostream, K.vb_in = t.vb_in, K.vb_out = t.vb_out, K.locale = t.locale, K.setw = t.setw;
  memcpy(K.lock, t.lock, sizeof K.lock);
  slots_seen();
  return 1;
}
static int learn(rc_ctx *c) {
  if (looking) return 0;
  rc_ctx before = *c;
  pthread_mutex_lock(&learning);
  looking = 1;
  if (!K.state) {
    c->r[4] = (uint32_t)c->r[4] - 64;
    int s = w32_crt_own ? given() : look(c);
    *c = before;
    if (s != 1) fprintf(stderr, "lp: msvcp100 is not as expected: its streams run translated\n");
    __atomic_store_n(&K.state, s, __ATOMIC_RELEASE);
  }
  looking = 0;
  pthread_mutex_unlock(&learning);
  return K.state == 1;
}
static inline int known(rc_ctx *c) {
  int s = __atomic_load_n(&K.state, __ATOMIC_ACQUIRE);
  return s ? s == 1 : learn(c);
}

// --- _Lockit and the locale's count --------------------------------------------------------------------------------
FN(lockit, "??0_Lockit@std@@QAE@H@Z") {
  uint32_t o = self(c), id = A(0);
  if ((id > 3 && !w32_crt_own) || !known(c)) return 0;
  st(o, id);
  if (id < 4) w32_cs_enter(c, K.lock[id]);  // (there are no others)
  return done(c, o, 1);
}
FN(lockit_end, "??1_Lockit@std@@QAE@XZ") {
  uint32_t id = ld(self(c));
  if ((id > 3 && !w32_crt_own) || !known(c)) return 0;
  if (id < 4) w32_cs_leave(K.lock[id]);
  return done(c, (uint32_t)c->r[0], 0);
}
static uint32_t new_locale(rc_ctx *c) {  // new std::locale: a pointer to the shared one, which counts it
  uint32_t p = w32_heap_get(4, 0);
  if (!p) return 0;
  st(p, K.locale);
  w32_cs_enter(c, K.lock[0]);
  st(K.locale + 4, ld(K.locale + 4) + 1);
  w32_cs_leave(K.lock[0]);
  return p;
}
static int old_locale(rc_ctx *c, uint32_t p) {  // its end; 0: it isn't the shared one, or its last user
  if (!p || ld(p) != K.locale) return w32_crt_own;  // (there is no other)
  w32_cs_enter(c, K.lock[0]);
  uint32_t n = ld(K.locale + 4);
  if (n > 1) st(K.locale + 4, n - 1);
  w32_cs_leave(K.lock[0]);
  if (n <= 1 && !w32_crt_own) return 0;
  w32_heap_free(p);
  return 1;
}

// --- basic_streambuf -----------------------------------------------------------------------------------------------
FN(sb_ctor, "??0" SB "IAE@XZ") {
  if (!known(c)) return 0;
  uint32_t o = self(c), lock = w32_heap_get(24, 0), loc = lock ? new_locale(c) : 0;
  if (!loc) {
    w32_heap_free(lock);
    return 0;
  }
  w32_cs_init(lock);
  uint32_t w[15] = {K.vt_streambuf, lock,     0, 0, o + 8,    o + 0xc,  0,  0, o + 0x18,
                    o + 0x1c,       0,        0, o + 0x28, o + 0x2c, loc};
  memcpy(RC32_H(o), w, sizeof w);
  return done(c, o, 0);
}
FN(sb_dtor, "??1" SB "UAE@XZ") {
  uint32_t o = self(c), lock = ld(o + SB_LOCK);
  if (!known(c) || (!lock && !w32_crt_own) || !old_locale(c, ld(o + SB_LOCALE))) return 0;
  if (K.end_streambuf) st(o, K.end_streambuf);
  if (lock) w32_cs_delete(lock);
  w32_heap_free(lock);
  return done(c, (uint32_t)c->r[0], 0);
}
FN(sb_lock, "?_Lock@" SB "UAEXXZ") {
  w32_cs_enter(c, ld(self(c) + SB_LOCK));
  return done(c, (uint32_t)c->r[0], 0);
}
FN(sb_unlock, "?_Unlock@" SB "UAEXXZ") {
  w32_cs_leave(ld(self(c) + SB_LOCK));
  return done(c, (uint32_t)c->r[0], 0);
}
static int32_t left(uint32_t o, uint32_t next, uint32_t count) {  // what the get area (SB_G..) or the put area has left
  return ld(ld(o + next)) ? (int32_t)ld(ld(o + count)) : 0;
}
static uint32_t advance(uint32_t o, uint32_t next, uint32_t count, uint32_t n) {  // n characters taken: where they are
  uint32_t pn = ld(o + next), pc = ld(o + count), p = ld(pn);
  st(pc, ld(pc) - n);
  st(pn, p + n);
  return p;
}
static uint32_t put1(rc_ctx *c, uint32_t o, uint32_t ch) {
  if (left(o, SB_PNEXT, SB_PLEFT) > 0) {
    *(uint8_t *)RC32_H(advance(o, SB_PNEXT, SB_PLEFT, 1)) = (uint8_t)ch;
    return ch & 0xff;
  }
  ch &= 0xff;
  return vcall(c, o, V_OVERFLOW, &ch, 1, 0);
}
static uint32_t peek(rc_ctx *c, uint32_t o) {
  return left(o, SB_GNEXT, SB_GLEFT) > 0 ? *(uint8_t *)RC32_H(ld(ld(o + SB_GNEXT))) : vcall(c, o, V_UNDERFLOW, 0, 0, 0);
}
static uint32_t take1(rc_ctx *c, uint32_t o) {
  if (left(o, SB_GNEXT, SB_GLEFT) > 0) return *(uint8_t *)RC32_H(advance(o, SB_GNEXT, SB_GLEFT, 1));
  return vcall(c, o, V_UFLOW, 0, 0, 0);
}
// Whether a virtual function of the buffer is msvcp100's. (A program's table may have the program's own jump to it: ff
// 25)
static int own_slot(uint32_t sb, int slot) {
  uint32_t g = ld(ld(sb) + 4 * (uint32_t)slot), is = K.fn[slot];
  return g == is || (g && *(uint16_t *)RC32_H(g) == 0x25ff && ld(ld(g + 2)) == is);
}
FN(sb_sputc, "?sputc@" SB "QAEHD@Z") { return done(c, put1(c, self(c), A(0)), 1); }
FN(sb_pninc, "?_Pninc@" SB "IAEPADXZ") { return done(c, advance(self(c), SB_PNEXT, SB_PLEFT, 1), 0); }
static int64_t count_arg(rc_ctx *c, int k) { return (int64_t)((uint64_t)A(k + 1) << 32 | A(k)); }
FN(sb_xsputn, "?xsputn@" SB "MAE_JPBD_J@Z") {
  uint32_t o = self(c), s = A(0);
  int64_t n = count_arg(c, 1), k = 0;
  while (k < n) {
    int32_t room = left(o, SB_PNEXT, SB_PLEFT);
    if (room > 0) {
      uint32_t m = n - k < room ? (uint32_t)(n - k) : (uint32_t)room;
      memmove(RC32_H(advance(o, SB_PNEXT, SB_PLEFT, m)), RC32_H(s + (uint32_t)k), m);
      k += m;
    } else {
      uint32_t ch = *(uint8_t *)RC32_H(s + (uint32_t)k);
      if (vcall(c, o, V_OVERFLOW, &ch, 1, 0) == NONE) break;
      k++;
    }
  }
  return done64(c, k, 3);
}
static int64_t many(rc_ctx *c, uint32_t o, int slot, uint32_t s, uint32_t lo, uint32_t hi) {  // xsputn, xsgetn
  uint32_t a[3] = {s, lo, hi}, h, l = vcall(c, o, slot, a, 3, &h);
  return (int64_t)((uint64_t)h << 32 | l);
}
FN(sb_sputn, "?sputn@" SB "QAE_JPBD_J@Z") { return done64(c, many(c, self(c), V_XSPUTN, A(0), A(1), A(2)), 3); }
FN(sb_uflow, "?uflow@" SB "MAEHXZ") {
  uint32_t o = self(c), r = vcall(c, o, V_UNDERFLOW, 0, 0, 0);
  if (r != NONE) r = *(uint8_t *)RC32_H(advance(o, SB_GNEXT, SB_GLEFT, 1));
  return done(c, r, 0);
}
FN(sb_xsgetn, "?xsgetn@" SB "MAE_JPAD_J@Z") {
  uint32_t o = self(c), s = A(0);
  int64_t n = count_arg(c, 1), k = 0;
  while (k < n) {
    int32_t have = left(o, SB_GNEXT, SB_GLEFT);
    if (have > 0) {
      uint32_t m = n - k < have ? (uint32_t)(n - k) : (uint32_t)have;
      memmove(RC32_H(s + (uint32_t)k), RC32_H(advance(o, SB_GNEXT, SB_GLEFT, m)), m);
      k += m;
    } else {
      uint32_t ch = vcall(c, o, V_UFLOW, 0, 0, 0);
      if (ch == NONE) break;
      *(uint8_t *)RC32_H(s + (uint32_t)k++) = (uint8_t)ch;
    }
  }
  return done64(c, k, 3);
}
FN(sb_setbuf, "?setbuf@" SB "MAEPAV12@PAD_J@Z") { return done(c, self(c), 3); }

// --- basic_ios -----------------------------------------------------------------------------------------------------
// Whether the functions below can do what is asked of a stream: it throws nothing by itself, nor the one tied to it,
// and its locale is the one that new streams have
static int plain(uint32_t s) {
  uint32_t io = ios_of(s), tie = ld(io + IOS_TIE), loc = ld(io + IOS_LOCALE);
  return w32_crt_own || (!ld(io + IOS_EXCEPT) && (!tie || !ld(ios_of(tie) + IOS_EXCEPT)) && loc &&
                         ld(loc) == K.locale && w32_crt_c_locale());
}
static void to_state(uint32_t io, uint32_t state) {
  if (!ld(io + IOS_BUFFER)) state |= BADBIT;
  st(io + IOS_STATE, state & STATE);
}
// exceptions() has one of the state's bits: what it throws, with the buffer locked by this call or 0
static _Noreturn void state_thrown(rc_ctx *c, uint32_t io, uint32_t locked) {
  uint32_t is = ld(io + IOS_STATE) & ld(io + IOS_EXCEPT);
  if (locked) vcall(c, locked, V_UNLOCK, 0, 0, 0);
  w32_own_throw(c, W32_OWN_FAILURE, is & BADBIT ? "ios_base::badbit set" : is & FAILBIT ? "ios_base::failbit set"
                                                                                         : "ios_base::eofbit set");
}
static void add_state(rc_ctx *c, uint32_t io, uint32_t s, uint32_t locked) {
  if (!s) return;
  to_state(io, ld(io + IOS_STATE) | s);
  if (__builtin_expect(ld(io + IOS_STATE) & ld(io + IOS_EXCEPT), 0)) state_thrown(c, io, locked);
}
static int ios_init(rc_ctx *c, uint32_t io, uint32_t sb) {
  uint32_t loc = new_locale(c);
  if (!loc) return 0;
  uint32_t w[8] = {0, sb ? 0 : BADBIT, 0, SKIPWS | DEC, 6, 0, 0, 0};
  memcpy(RC32_H(io + IOS_NUMBER), w, sizeof w);
  st(io + IOS_WORDS, 0);
  st(io + IOS_CALLS, 0);
  st(io + IOS_LOCALE, loc);
  st(io + IOS_BUFFER, sb);
  st(io + IOS_TIE, 0);
  *(uint8_t *)RC32_H(io + IOS_FILL) = ' ';
  return 1;
}
FN(ios_ctor, "??0" IOS "IAE@XZ") {
  if (!known(c)) return 0;
  st(self(c), K.vt_ios);
  return done(c, self(c), 0);
}
FN(ios_dtor, "??1" IOS "UAE@XZ") {
  uint32_t io = self(c);
  if (!known(c) || (!w32_crt_own && (ld(io + IOS_NUMBER) || ld(io + IOS_WORDS) || ld(io + IOS_CALLS))) ||
      !old_locale(c, ld(io + IOS_LOCALE)))
    return 0;
  if (K.end_ios) st(io, K.end_ios);
  return done(c, (uint32_t)c->r[0], 0);
}
static _Noreturn void thrown_again(rc_ctx *c, uint32_t io, int again) {
  if (again) w32_own_rethrow(c);
  state_thrown(c, io, 0);
}
FN(ios_clear, "?clear@" IOS "QAEXH_N@Z") {  // (state, whether a failure is what was thrown last)
  uint32_t io = self(c), s = (A(0) | (ld(io + IOS_BUFFER) ? 0 : BADBIT)) & STATE;
  if (s & ld(io + IOS_EXCEPT) && !w32_crt_own) return 0;
  st(io + IOS_STATE, s);
  if (s & ld(io + IOS_EXCEPT)) thrown_again(c, io, A(1) & 0xff);
  return done(c, (uint32_t)c->r[0], 2);
}
FN(ios_setstate, "?setstate@" IOS "QAEXH_N@Z") {
  uint32_t io = self(c), s = (A(0) | ld(io + IOS_STATE) | (ld(io + IOS_BUFFER) ? 0 : BADBIT)) & STATE;
  if (A(0) && s & ld(io + IOS_EXCEPT) && !w32_crt_own) return 0;
  if (A(0)) st(io + IOS_STATE, s);
  if (A(0) && s & ld(io + IOS_EXCEPT)) thrown_again(c, io, A(1) & 0xff);
  return done(c, (uint32_t)c->r[0], 2);
}

// --- basic_ostream, basic_iostream: their making -------------------------------------------------------------------
// The constructors' last argument: the object is of this class, not a base of another's
FN(os_ctor, "??0" OS "QAE@" A_SB "_N@Z") {  // (streambuf, one of the standard streams, last)
  uint32_t o = self(c);
  if (!known(c) || (A(1) & 0xff && !w32_crt_own)) return 0;
  uint32_t vb = A(2) ? K.vb_ostream : ld(o), io = o + ld(vb + 4);
  if (!ios_init(c, io, A(0))) return 0;
  st(o, vb);
  st(io, K.vt_ostream);
  return done(c, o, 3);
}
FN(ios2_ctor, "??0" ISOS "QAE@" A_SB "@Z") {  // (streambuf, last)
  uint32_t o = self(c);
  if (!known(c)) return 0;
  uint32_t in = A(1) ? K.vb_in : ld(o), io = o + ld(in + 4);
  if (!ios_init(c, io, A(0))) return 0;
  st(o, in);
  if (A(1)) st(o + 0x10, K.vb_out);
  w32_wr64(o + 8, 0);
  st(io, K.vt_iostream);
  return done(c, o, 2);
}
FN(ios2_dtor, "??1" ISOS "UAE@XZ") {  // (called with where the ios is in one that is no base; that goes after it)
  if (!known(c)) return 0;
  if (K.end_iostream) st(ios_of(self(c) - 0x18), K.end_iostream);
  return done(c, (uint32_t)c->r[0], 0);
}

// --- what is done before and after each use of a stream ------------------------------------------------------------
static void call_sync(rc_ctx *c, void *r) {
  uint32_t *v = r;
  v[1] = vcall(c, v[0], V_SYNC, 0, 0, 0);
}
// A stream with unitbuf writes out each time. (What that throws leaves no trace)
static void osfx(rc_ctx *c, uint32_t s) {
  uint32_t io = ios_of(s), sb = ld(io + IOS_BUFFER), v[2] = {sb, 0};
  if (ld(io + IOS_STATE) & (FAILBIT | BADBIT) || !(ld(io + IOS_FLAGS) & UNITBUF) || !sb) return;
  if (!w32_guest_try(c, call_sync, v, 0) && v[1] == NONE) to_state(io, ld(io + IOS_STATE) | BADBIT);
}
static uint32_t uncaught(rc_ctx *c) {
  static uint32_t at;
  uint32_t f = __atomic_load_n(&at, __ATOMIC_RELAXED);
  if (!f) __atomic_store_n(&at, f = crt_export("__uncaught_exception"), __ATOMIC_RELAXED);
  return f ? rc32_call(c, f, 0, 0, 0, 0, 0) : 0;
}
static void leave(rc_ctx *c, uint32_t s, int out) {
  uint32_t io = ios_of(s), sb = ld(io + IOS_BUFFER);
  if (out && ld(io + IOS_FLAGS) & UNITBUF && !(uncaught(c) & 0xff)) osfx(c, s);
  if (sb) vcall(c, sb, V_UNLOCK, 0, 0, 0);
}
static void flush(rc_ctx *c, uint32_t s) {
  uint32_t io = ios_of(s), sb = ld(io + IOS_BUFFER);
  if (!(ld(io + IOS_STATE) & (FAILBIT | BADBIT)) && sb && vcall(c, sb, V_SYNC, 0, 0, 0) == NONE) add_state(c, io, BADBIT, 0);
}
static void call_flush(rc_ctx *c, void *s) { flush(c, *(uint32_t *)s); }
static int enter(rc_ctx *c, uint32_t s) {  // 1 when the stream may be used
  uint32_t io = ios_of(s), sb = ld(io + IOS_BUFFER), tie = ld(io + IOS_TIE);
  if (sb) vcall(c, sb, V_LOCK, 0, 0, 0);
  if (!ld(io + IOS_STATE) && tie) passing(c, call_flush, &tie, sb);
  return !ld(io + IOS_STATE);
}
FN(os_flush, "?flush@" OS "QAEAAV12@XZ") {
  uint32_t o = self(c);
  if (!known(c) || !plain(o)) return 0;
  flush(c, o);
  return done(c, o, 0);
}
FN(os_osfx, "?_Osfx@" OS "QAEXXZ") {
  uint32_t o = self(c);
  if (!known(c) || !plain(o)) return 0;
  osfx(c, o);
  return done(c, (uint32_t)c->r[0], 0);
}

// --- << ------------------------------------------------------------------------------------------------------------
// A number's text, filled up to the width: in front of it, behind it (left), or after its first `head` characters
// (internal: a sign, 0x). The width is 0 after it
typedef struct { uint32_t io, sb; const char *t; int n, head, ok; } text;
static void put_text(rc_ctx *c, void *arg) {
  text *x = arg;
  uint32_t adj = ld(x->io + IOS_FLAGS) & ADJUST;
  int64_t width = ld64(x->io + IOS_WIDTH), pad = width > x->n ? width - x->n : 0;
  uint8_t fill = *(uint8_t *)RC32_H(x->io + IOS_FILL);
  int at = adj == LEFT ? x->n : adj == INTERNAL ? x->head : 0;
  for (int k = 0; k <= x->n; k++) {  // (one that fails doesn't keep the next from being tried)
    if (k == x->n) w32_wr64(x->io + IOS_WIDTH, 0);
    if (k == at)
      for (; pad; pad--) x->ok &= put1(c, x->sb, fill) != NONE;
    if (k < x->n) x->ok &= put1(c, x->sb, (uint8_t)x->t[k]) != NONE;
  }
}
static void text_out(rc_ctx *c, uint32_t io, const char *t, int n, int head) {
  text x = {io, ld(io + IOS_BUFFER), t, n, head, 1};
  int64_t width = ld64(io + IOS_WIDTH);
  if (left(x.sb, SB_PNEXT, SB_PLEFT) >= (width > n ? width : n)) put_text(c, &x);  // (it calls nothing then)
  else if (guarded(c, put_text, &x, x.sb, io) || !x.ok) add_state(c, io, BADBIT, x.sb);
}
static int put_whole(rc_ctx *c, uint32_t v) {
  uint32_t o = self(c);
  if (!known(c) || !plain(o)) return 0;
  if (enter(c, o)) {
    uint32_t io = ios_of(o), fl = ld(io + IOS_FLAGS), base = fl & BASE;
    char t[24], *p = t + sizeof t;
    uint32_t by = base == OCT ? 8 : base == HEX ? 16 : 10, x = v;
    do *--p = (fl & UPPER ? "0123456789ABCDEF" : "0123456789abcdef")[x % by];
    while (x /= by);
    int head = 0;
    if (fl & SHOWBASE && v && by == 8) *--p = '0';
    if (fl & SHOWBASE && v && by == 16) *--p = fl & UPPER ? 'X' : 'x', *--p = '0', head = 2;
    text_out(c, io, p, (int)(t + sizeof t - p), head);
  }
  leave(c, o, 1);
  return done(c, o, 1);
}
FN(os_ushort, "??6" OS "QAEAAV01@G@Z") { return put_whole(c, A(0) & 0xffff); }
FN(os_uint, "??6" OS "QAEAAV01@I@Z") { return put_whole(c, A(0)); }
// A double's digits are msvcr100's: printf's, asked for with the stream's flags
FN(os_double, "??6" OS "QAEAAV01@N@Z") {
  static uint32_t at;
  uint32_t o = self(c), esp = (uint32_t)c->r[4], print = __atomic_load_n(&at, __ATOMIC_RELAXED);
  if (!known(c) || !plain(o)) return 0;
  uint32_t io = ios_of(o), fl = ld(io + IOS_FLAGS), form = fl & (SCIENTIFIC | FIXED);
  int64_t prec = ld64(io + IOS_PRECISION);
  double v;
  memcpy(&v, RC32_H(esp + 4), 8);
  if (form == (SCIENTIFIC | FIXED) || prec > 30 || !(v < 1e30 && v > -1e30) || (prec < 0 && form == FIXED)) {
    if (!w32_crt_own) return 0;
    if (prec > 500) prec = 500;
    if (prec < 0) prec = 6;
  }
  if (!print) __atomic_store_n(&at, print = crt_export("_snprintf"), __ATOMIC_RELAXED);
  if (!print) return 0;
  if (prec <= 0 && form != FIXED && form != (SCIENTIFIC | FIXED)) prec = 6;
  if (enter(c, o)) {
    char f[16], t[1000];
    int k = 0;
    f[k++] = '%';
    if (fl & SHOWPOS) f[k++] = '+';
    if (fl & SHOWPOINT) f[k++] = '#';
    f[k++] = '.', f[k++] = '*';
    f[k++] = (char)((form == FIXED ? 'f' : form == SCIENTIFIC ? 'e' : form ? 'a' : 'g') - (fl & UPPER && form != FIXED ? 32 : 0));
    f[k] = 0;
    uint32_t text = esp - 1032, format = esp - 1048, a[6] = {text, sizeof t, format, (uint32_t)prec};
    memcpy(RC32_H(format), f, sizeof f);
    memcpy(a + 4, &v, 8);
    c->r[4] = esp - 1064;
    int n = (int)rc32_call(c, print, a, 6, 0, 0, 0);
    c->r[4] = esp;
    if (n < 0 || n >= (int)sizeof t) rc_fail("w32: a double's text is too long", (uint32_t)n);
    memcpy(t, RC32_H(text), (size_t)n);
    text_out(c, io, t, n, t[0] == '-' || t[0] == '+');
  }
  leave(c, o, 1);
  return done(c, o, 2);
}

// --- what is not formatted -----------------------------------------------------------------------------------------
typedef struct { uint32_t sb, a[5]; int slot; int64_t r; } request;
static void call_many(rc_ctx *c, void *arg);
static int moved(rc_ctx *c, request *q, int64_t n, uint32_t io) {  // xsputn or xsgetn of the n characters. 0: it threw
  int put = q->slot == V_XSPUTN, next = put ? SB_PNEXT : SB_GNEXT, count = put ? SB_PLEFT : SB_GLEFT;
  if (n > 0 && n <= left(q->sb, (uint32_t)next, (uint32_t)count) && own_slot(q->sb, q->slot)) {  // (they are all there)
    uint32_t p = advance(q->sb, (uint32_t)next, (uint32_t)count, (uint32_t)n);
    memmove(RC32_H(put ? p : q->a[0]), RC32_H(put ? q->a[0] : p), (size_t)n);
    q->r = n;
    return 1;
  }
  return !guarded(c, call_many, q, q->sb, io);
}
static void call_many(rc_ctx *c, void *arg) {
  request *q = arg;
  q->r = q->slot ? many(c, q->sb, q->slot, q->a[0], q->a[1], q->a[2]) : (int32_t)put1(c, q->sb, q->a[0]);
}
FN(os_put, "?put@" OS "QAEAAV12@D@Z") {
  uint32_t o = self(c), io = ios_of(o);
  if (!known(c) || !plain(o)) return 0;
  request q = {ld(io + IOS_BUFFER), {A(0)}, 0, 0};
  int ok = enter(c, o);
  if (!ok || guarded(c, call_many, &q, q.sb, io) || q.r == -1) add_state(c, io, BADBIT, q.sb);
  leave(c, o, 1);
  return done(c, o, 1);
}
FN(os_write, "?write@" OS "QAEAAV12@PBD_J@Z") {  // (text, count)
  uint32_t o = self(c), io = ios_of(o);
  if (!known(c) || !plain(o)) return 0;
  request q = {ld(io + IOS_BUFFER), {A(0), A(1), A(2)}, V_XSPUTN, 0};
  int64_t n = count_arg(c, 1);
  int ok = enter(c, o);
  if (!ok || !moved(c, &q, n, io) || q.r != n) add_state(c, io, BADBIT, q.sb);
  leave(c, o, 1);
  return done(c, o, 3);
}
FN(is_read, "?read@" IS "QAEAAV12@PAD_J@Z") {  // (into, count)
  uint32_t o = self(c), io = ios_of(o);
  if (!known(c) || !plain(o)) return 0;
  request q = {ld(io + IOS_BUFFER), {A(0), A(1), A(2)}, V_XSGETN, 0};
  int64_t n = count_arg(c, 1);
  w32_wr64(o + 8, 0);
  if (!enter(c, o)) {
    add_state(c, io, FAILBIT, q.sb);
  } else if (!moved(c, &q, n, io)) {
    add_state(c, io, BADBIT, q.sb);
  } else {
    w32_wr64(o + 8, (uint64_t)q.r);
    if (q.r != n) add_state(c, io, EOFBIT | FAILBIT, q.sb);
  }
  leave(c, o, 0);
  return done(c, o, 3);
}
// fpos: {offset 64, a file's position 64, the state of a conversion}, 24 bytes, returned where the caller says
static int64_t seekoff(rc_ctx *c, uint32_t sb, uint32_t into, uint32_t lo, uint32_t hi, uint32_t way, uint32_t which) {
  uint32_t a[5] = {into, lo, hi, way, which};
  vcall(c, sb, V_SEEKOFF, a, 5, 0);
  return ld64(into) + ld64(into + 8);
}
static void call_seek(rc_ctx *c, void *arg) {
  request *q = arg;
  uint32_t esp = (uint32_t)c->r[4];
  c->r[4] = esp - 32;
  q->r = seekoff(c, q->sb, esp - 24, q->a[0], q->a[1], q->a[2], q->a[3]);
  c->r[4] = esp;
}
static int seek(rc_ctx *c, uint32_t which) {  // (offset, way)
  uint32_t o = self(c), io = ios_of(o);
  if (!known(c) || !plain(o)) return 0;
  request q = {ld(io + IOS_BUFFER), {A(0), A(1), A(2), which}, 0, 0};
  if (!(ld(io + IOS_STATE) & (FAILBIT | BADBIT))) {
    call_seek(c, &q);  // (what it throws is the caller's)
    if (q.r == -1) add_state(c, io, FAILBIT, 0);
  }
  return done(c, o, 3);
}
FN(is_seekg, "?seekg@" IS "QAEAAV12@_JH@Z") { return seek(c, 1); }
FN(os_seekp, "?seekp@" OS "QAEAAV12@_JH@Z") { return seek(c, 2); }
FN(is_tellg, "?tellg@" IS "QAE?AV?$fpos@H@2@XZ") {  // (fpos *)
  uint32_t o = self(c), io = ios_of(o), into = A(0);
  if (!known(c) || !plain(o)) return 0;
  if (!(ld(io + IOS_STATE) & (FAILBIT | BADBIT))) {
    seekoff(c, ld(io + IOS_BUFFER), into, 0, 0, 1, 1);
  } else {
    w32_wr64(into, ~0ull);
    w32_wr64(into + 8, 0);
    st(into + 16, 0);
  }
  return done(c, into, 1);
}

// --- >> ------------------------------------------------------------------------------------------------------------
FN(is_manip, "??5" IS "QAEAAV01@P6AAAV?$basic_ios@DU?$char_traits@D@std@@@1@AAV21@@Z@Z") {  // hex and its like
  uint32_t o = self(c), io = ios_of(o);
  rc32_call(c, A(0), &io, 1, 0, 0, 0);
  return done(c, o, 1);
}
// The stream's characters one by one, each looked at once: `ch` is what is next (NONE at the end, for good), -2 when it
// has yet to be looked at
typedef struct { uint32_t io, sb, ch, flags; uint64_t top, v; int minus, fail, over; } number;
static uint32_t next(rc_ctx *c, number *x) {
  if (x->ch == (uint32_t)-2) x->ch = peek(c, x->sb);
  return x->ch;
}
static void step(rc_ctx *c, number *x) { x->ch = take1(c, x->sb) == NONE ? NONE : (uint32_t)-2; }
static int digit(uint32_t ch) {
  return ch - '0' < 10 ? (int)(ch - '0') : (ch | 32) - 'a' < 6 ? (int)((ch | 32) - 'a') + 10 : 99;
}
// [+-] [0x] digits, of the base that the flags say; none: as in C. over: it is more than `top`
static void get_number(rc_ctx *c, void *arg) {
  number *x = arg;
  uint32_t b = x->flags & BASE, base = b == OCT ? 8 : b == HEX ? 16 : b ? 10 : 0, minus = next(c, x) == '-';
  int any = 0, over = 0;
  uint64_t v = 0;
  if (minus || next(c, x) == '+') step(c, x);
  if (next(c, x) == '0') {
    any = 1;
    step(c, x);
    if ((base == 0 || base == 16) && (next(c, x) | 32) == 'x') base = 16, any = 0, step(c, x);
    else if (!base) base = 8;
  }
  if (!base) base = 10;
  for (; next(c, x) != NONE && digit(x->ch) < (int)base; step(c, x), any = 1) {
    uint32_t d = (uint32_t)digit(x->ch);
    if (v > (x->top - d) / base) over = 1;
    v = v * base + d;
  }
  x->fail = !any || over;
  x->over = over, x->minus = minus, x->v = v;
}
static int is_space(uint32_t ch) { return ch == ' ' || ch - 9 < 5; }
typedef struct { uint32_t io, sb, state; } spaces;
static void skip_spaces(rc_ctx *c, void *arg) {
  spaces *x = arg;
  uint32_t ch = peek(c, x->sb);
  while (ch != NONE && is_space(ch)) {
    if (left(x->sb, SB_GNEXT, SB_GLEFT) > 1) advance(x->sb, SB_GNEXT, SB_GLEFT, 1), ch = peek(c, x->sb);
    else ch = take1(c, x->sb) == NONE ? NONE : peek(c, x->sb);
  }
  if (ch == NONE) x->state = EOFBIT;
}
static int get_whole(rc_ctx *c, uint64_t top, int size) {  // (read as an unsigned long, or of 64 bits, which has errno)
  uint32_t o = self(c), to = A(0);
  if (!known(c) || !plain(o)) return 0;
  uint32_t io = ios_of(o), sb = ld(io + IOS_BUFFER);
  int ok = enter(c, o);
  if (ok && ld(io + IOS_FLAGS) & SKIPWS) {
    spaces s = {io, sb, 0};
    if (guarded(c, skip_spaces, &s, sb, io)) s.state = BADBIT;
    add_state(c, io, s.state, sb);
    ok = !ld(io + IOS_STATE);
  }
  if (!ok) {
    add_state(c, io, FAILBIT, sb);
  } else {
    number x = {io, sb, (uint32_t)-2, ld(io + IOS_FLAGS), size == 8 ? top : 0xffffffffu};
    if (guarded(c, get_number, &x, sb, io)) {
      add_state(c, io, BADBIT, sb);
    } else {
      uint64_t v = x.minus ? 0 - x.v : x.v;
      if (x.over) w32_crt_errno(c, W32_ERANGE);
      x.fail |= x.v > top;
      if (!x.fail) memcpy(RC32_H(to), &v, (size_t)size);
      add_state(c, io, (x.fail ? FAILBIT : 0) | (x.ch == NONE ? EOFBIT : 0), sb);
    }
  }
  leave(c, o, 0);
  return done(c, o, 1);
}
FN(is_ushort, "??5" IS "QAEAAV01@AAG@Z") { return get_whole(c, 0xffff, 2); }
FN(is_uint, "??5" IS "QAEAAV01@AAI@Z") { return get_whole(c, 0xffffffffu, 4); }
FN(is_ulonglong, "??5" IS "QAEAAV01@AA_K@Z") { return get_whole(c, ~0ull, 8); }

// --- the small ones ------------------------------------------------------------------------------------------------
// {a function (ios_base &, the width), the width}, where the caller says
FN(setw, "?setw@std@@YA?AU?$_Smanip@_J@1@_J@Z") {
  uint32_t to = A(0);
  if (!known(c)) return 0;
  st(to, K.setw);
  w32_wr64(to + 8, (uint64_t)count_arg(c, 1));
  return done(c, to, 0);
}
FN(container, "??0_Container_base12@std@@QAE@XZ") { st(self(c), 0); return done(c, self(c), 0); }
// Four names stand for several functions each, as Microsoft's linker made one of those that are the same: they do
// nothing
FN(container_end, "??1_Container_base12@std@@QAE@XZ") { return done(c, (uint32_t)c->r[0], 0); }
FN(codecvt_init, "?_Init@?$codecvt@DDH@std@@IAEXABV_Locinfo@2@@Z") { return done(c, (uint32_t)c->r[0], 1); }
FN(denorm_short, "?denorm_min@?$numeric_limits@F@std@@SAFXZ") { return done(c, 0, 0); }
FN(denorm_int64, "?denorm_min@?$numeric_limits@_J@std@@SA_JXZ") { return done64(c, 0, 0); }
FN(uncaught, "?uncaught_exception@std@@YA_NXZ") {
  uint32_t r = uncaught(c);
  return done(c, r, 0);
}

// _Xlength_error and _Xout_of_range throw what std::exception's constructor makes of the text, as a class of
// msvcp100's: its table and its type, which are seen when the pair's own function throws once
typedef struct { stream_fn *f; uint32_t table, type; int state; } thrown;
static void throw_once(rc_ctx *c, void *f) {
  uint32_t a = w32_heap_alloc(4);
  own(c, f, 0, &a, 1);
}
static int throws(rc_ctx *c, thrown *t) {
  if (looking || w32_crt_own) return 0;
  pthread_mutex_lock(&learning);
  looking = 1;
  if (!t->state) {
    guard g;
    uint32_t size = 0;
    int threw = under(c, throw_once, t->f, 0, 1, &g, 0);
    if (threw && g.type) size = ld(ld(ld(g.type + 12) + 4) + 20);  // (its first catchable type's)
    t->table = g.object[0], t->type = g.type;
    t->state = size == 12 && g.object[2] ? 1 : 2;
  }
  looking = 0;
  pthread_mutex_unlock(&learning);
  if (t->state != 1) return 0;
  uint32_t esp = (uint32_t)c->r[4], o = esp - 32, text = esp - 36,
           make = crt_export("??0exception@std@@QAE@ABQBD@Z"), throw = crt_export("_CxxThrowException");
  if (!make || !throw) return 0;
  st(text, A(0));
  c->r[4] = esp - 48;
  rc32_call(c, make, &text, 1, o, 0, 0);
  st(o, t->table);
  rc32_call(c, throw, (uint32_t[]){o, t->type}, 2, 0, 0, 0);
  rc_fail("w32: _CxxThrowException came back", 0);
}
static thrown length_error, out_of_range;
FN(xlength, "?_Xlength_error@std@@YAXPBD@Z") { return length_error.f = &f_xlength, throws(c, &length_error); }
FN(xrange, "?_Xout_of_range@std@@YAXPBD@Z") { return out_of_range.f = &f_xrange, throws(c, &out_of_range); }

// set_new_handler: msvcr100's _set_new_handler has the one that `new` calls, a function (the size) that says whether to
// try again. A program's own, which has neither, is called by this file's
static uint32_t new_handler, caller;
static uint64_t on_no_memory(rc_ctx *c, uint32_t unused, const uint32_t *a) {
  uint32_t h = __atomic_load_n(&new_handler, __ATOMIC_ACQUIRE);
  if (h) rc32_call(c, h, 0, 0, 0, 0, 0);
  return h != 0;
}
FN(new_handler, "?set_new_handler@std@@YAP6AXXZP6AXXZ@Z") {
  uint32_t set = crt_export("?_set_new_handler@@YAP6AHI@ZP6AHI@Z@Z"), h = A(0);
  if (!set) return 0;
  static pthread_mutex_t setting = PTHREAD_MUTEX_INITIALIZER;  // (the two are set together, as the export has it)
  pthread_mutex_lock(&setting);
  uint32_t was = __atomic_exchange_n(&new_handler, h, __ATOMIC_ACQ_REL), a = h ? caller : 0;
  rc32_call(c, set, &a, 1, 0, 0, 0);
  pthread_mutex_unlock(&setting);
  return done(c, was, 0);
}

static stream_fn *const fns[] = {
    &f_sb_ctor, &f_sb_dtor, &f_sb_lock, &f_sb_unlock, &f_sb_sputc, &f_sb_pninc, &f_sb_xsputn, &f_sb_sputn, &f_sb_uflow,
    &f_sb_xsgetn, &f_sb_setbuf, &f_ios_ctor, &f_ios_dtor, &f_ios_clear, &f_ios_setstate, &f_os_ctor, &f_ios2_ctor,
    &f_ios2_dtor, &f_os_flush, &f_os_osfx, &f_os_ushort, &f_os_uint, &f_os_double, &f_os_put, &f_os_write, &f_is_read,
    &f_is_seekg, &f_os_seekp, &f_is_tellg, &f_is_manip, &f_is_ushort, &f_is_uint, &f_is_ulonglong, &f_lockit,
    &f_lockit_end, &f_setw, &f_container, &f_container_end, &f_codecvt_init, &f_denorm_short, &f_denorm_int64,
    &f_uncaught, &f_xlength, &f_xrange, &f_new_handler,
};

// --- the check -----------------------------------------------------------------------------------------------------
// LP_NATIVE_STREAMS=check: a call that asks nothing of the program's own code, and makes nothing, can be made twice. It
// is: natively, then, with the memory put back, translated, whose answer stands. For a stream that is one with nothing
// tied to it, whose buffer has the room, or the whole number, and locks itself as msvcp100's do. The others are made
// natively
static uint32_t calm(rc_ctx *c, uint32_t s, w32_crt_area *a) {  // the stream's buffer, or 0
  uint32_t io = ios_of(s), sb = ld(io + IOS_BUFFER);
  if (!known(c) || !plain(s) || !sb || ld(io + IOS_TIE) || ld(io + IOS_FLAGS) & UNITBUF ||
      ld(sb + SB_GNEXT) != sb + 0x18 || ld(sb + SB_PNEXT) != sb + 0x1c ||
      !own_slot(sb, V_LOCK) || !own_slot(sb, V_UNLOCK))
    return 0;
  a[0] = (w32_crt_area){io, 0x44}, a[1] = (w32_crt_area){sb, 0x3c};
  return sb;
}
static int room_for(rc_ctx *c, w32_crt_area *a, int64_t n) {
  uint32_t o = self(c), sb = calm(c, o, a);
  int64_t width = ld64(ios_of(o) + IOS_WIDTH);
  if (width > n) n = width;
  if (!sb || left(sb, SB_PNEXT, SB_PLEFT) < n || !own_slot(sb, V_XSPUTN)) return -1;
  a[2] = (w32_crt_area){ld(sb + 0x1c), (uint32_t)n};
  return 3;
}
static int a_number(rc_ctx *c, w32_crt_area *a) { return room_for(c, a, 128); }
static int a_char(rc_ctx *c, w32_crt_area *a) { return room_for(c, a, 1); }
static int a_text(rc_ctx *c, w32_crt_area *a) { return A(2) ? -1 : room_for(c, a, A(1)); }
static int a_whole(rc_ctx *c, w32_crt_area *a) {
  uint32_t sb = calm(c, self(c), a);
  int32_t n = sb ? left(sb, SB_GNEXT, SB_GLEFT) : 0, k = 0;
  const uint8_t *t = n > 0 ? RC32_H(ld(sb + 0x18)) : 0;
  while (k < n && is_space(t[k])) k++;
  if (k < n && (t[k] == '+' || t[k] == '-')) k++;
  while (k < n && (digit(t[k]) < 16 || (t[k] | 32) == 'x')) k++;
  a[2] = (w32_crt_area){A(0), 8};
  return k < n ? 3 : -1;
}
static int a_block(rc_ctx *c, w32_crt_area *a) {
  uint32_t sb = calm(c, self(c), a);
  if (!sb || A(2) || left(sb, SB_GNEXT, SB_GLEFT) < (int64_t)A(1) || !own_slot(sb, V_XSGETN)) return -1;
  a[2] = (w32_crt_area){A(0), A(1)}, a[3] = (w32_crt_area){self(c), 16};
  return 4;
}
static int a_state(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){self(c), 0x44}; return 1; }
static int a_word(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){self(c), 4}; return 1; }
static int a_width(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){A(0), 16}; return 1; }
static int a_none(rc_ctx *c, w32_crt_area *a) { return 0; }
// The result that counts: 0 none, else a mask of eax; edx too
static const struct { stream_fn *f; int (*writes)(rc_ctx *c, w32_crt_area *a); uint32_t eax, edx; } twice[] = {
    {&f_os_ushort, a_number, ~0u, 0}, {&f_os_uint, a_number, ~0u, 0}, {&f_os_double, a_number, ~0u, 0},
    {&f_os_put, a_char, ~0u, 0}, {&f_os_write, a_text, ~0u, 0}, {&f_is_ushort, a_whole, ~0u, 0},
    {&f_is_uint, a_whole, ~0u, 0}, {&f_is_ulonglong, a_whole, ~0u, 0}, {&f_is_read, a_block, ~0u, 0},
    {&f_ios_clear, a_state, 0, 0}, {&f_ios_setstate, a_state, 0, 0}, {&f_container, a_word, ~0u, 0},
    {&f_container_end, a_word, 0, 0}, {&f_setw, a_width, ~0u, 0}, {&f_sb_setbuf, a_none, ~0u, 0},
    {&f_codecvt_init, a_none, 0, 0}, {&f_denorm_short, a_none, 0xffff, 0}, {&f_denorm_int64, a_none, ~0u, ~0u},
    {&f_uncaught, a_none, 0xff, 0}};
static int checked(rc_ctx *c, stream_fn *f, int (*native)(rc_ctx *c)) {  // 0: it is to be made once, natively
  static long total, bad;
  w32_crt_area a[4];
  size_t k = 0, bytes = 0;
  while (k < sizeof twice / sizeof twice[0] && twice[k].f != f) k++;
  int n = k < sizeof twice / sizeof twice[0] ? twice[k].writes(c, a) : -1;
  for (int j = 0; j < n; j++) bytes += a[j].n;
  uint8_t *keep = n < 0 ? 0 : malloc(2 * bytes + 1), *p = keep;
  if (!keep) return 0;
  rc_ctx before = *c;
  for (int j = 0; j < n; p += a[j++].n) memcpy(p, RC32_H(a[j].at), a[j].n);
  int made = native(c);
  rc_ctx after = *c;
  if (made) {
    for (int j = 0; j < n; p += a[j++].n) memcpy(p, RC32_H(a[j].at), a[j].n);
    p = keep;
    for (int j = 0; j < n; p += a[j++].n) memcpy(RC32_H(a[j].at), p, a[j].n);
    *c = before;
  }
  translated(c, f);  // (what throws goes from here)
  if (made) {
    int same = !((c->r[0] ^ after.r[0]) & twice[k].eax) && !((c->r[2] ^ after.r[2]) & twice[k].edx) &&
               (uint32_t)c->r[4] == (uint32_t)after.r[4] && c->ret_to == after.ret_to;
    p = keep + bytes;
    for (int j = 0; j < n; p += a[j++].n) same &= !memcmp(p, RC32_H(a[j].at), a[j].n);
    long t = __atomic_add_fetch(&total, 1, __ATOMIC_RELAXED), b = __atomic_add_fetch(&bad, !same, __ATOMIC_RELAXED);
    if (!same && b <= 50) fprintf(stderr, "lp: LP_NATIVE_STREAMS=check: %s: another answer than msvcp100's\n", f->name);
    if (t == 100 || !(t % 10000))
      fprintf(stderr, "lp: LP_NATIVE_STREAMS=check: %ld calls, %ld differ\n", t, b);
  }
  free(keep);
  return 1;
}

int w32_crtstream_register(void) {
  const char *e = getenv("LP_NATIVE_STREAMS");
#ifdef __APPLE__
  int on = e && *e && *e != '0';
#else
  int on = !e || *e != '0';
#endif
  if (!on && !w32_crt_own) {
    fprintf(stderr, "lp: msvcp100's streams run translated (LP_NATIVE_STREAMS)\n");
    return 0;
  }
  checking = e && !strcmp(e, "check") && !w32_crt_own;
  if (checking)
    fprintf(stderr, "lp: LP_NATIVE_STREAMS=check: what of msvcp100 can be called twice is, natively and translated\n");
  catcher = w32_hostfn_new("a stream's handler of exceptions", W32_CDECL, 4, on_exception, 1);
  caller = w32_hostfn_new("the program's new handler", W32_CDECL, 1, on_no_memory, 0);
  int n = 0;
  for (size_t k = 0; k < sizeof fns / sizeof fns[0]; k++)
    n += !rc32_override_add("msvcp100.dll", fns[k]->name, fns[k]->entry);
  return n;
}
