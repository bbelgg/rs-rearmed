// msvcr100's exceptions, native: throwing, the C++ frame handler, __except's, setjmp and longjmp, and std::exception's
// own members (bound for every module as the math functions are: rc32_override_add). The runtime's dispatcher
// (rc32_seh.c) is ntdll's part, and the jump into a translated function's middle is its rc32_resume.
//
// The tables are the compiler's, in the game's image, in the form it documents by using it (clang writes the same ones:
// llvm/lib/CodeGen/AsmPrinter/WinException.cpp): a FuncInfo a frame (states to unwind, try blocks, their handlers) and
// a ThrowInfo a thrown type. The frame: ebp-12 the link, ebp-8 the thunk that brings the FuncInfo in eax, ebp-4 the
// state, ebp-16 the esp a catch goes on with. A state's destructor and a catch's body are pieces of the function that
// run on its ebp ("funclets"); a catch returns the address the function goes on at.
//
// While a catch's body runs, a node of ours is on the chain before its frame's (the guard): it stands for the try
// blocks inside the body, and holds the exception the body may throw again ("throw;"). It is in the guest's stack, as a
// jump out of the body drops the host's frames.
//
// Beside msvcr100's own handlers, translated, which its own few frames still use: a "throw;" here raises the
// exception with what it was thrown with, so they need nothing of this file's. Their "throw;" stays among themselves.
//
// LP_NATIVE_EH=0: msvcr100's run translated. =check: its casts and comparisons of types run beside the native ones. On
// Apple's systems they are off until somebody has run them there: LP_NATIVE_EH=1 turns them on.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_crt.h"  // the fences around a call
#include "win32_shims.h"

#define CXX 0xe06d7363u
#define LONGJUMP 0x80000026u
#define BREAKPOINT 0x80000003u
#define MAGIC1 0x19930520u  // also an exception's first word
#define MAGIC3 0x19930522u  // with the EHFlags word
#define UNWINDING 6
#define NONCONT 1

#define ld w32_rd32
#define st w32_wr32
static inline uint32_t arg(rc_ctx *c, int k) { return ld((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }
static inline void done(rc_ctx *c, uint32_t v, int n) {  // `ret 4n`
  c->r[0] = v;
  memcpy(&c->ret_to, RC32_H((uint32_t)c->r[4]), 4);
  c->r[4] = (uint32_t)(c->r[4] + 4 + 4 * (uint32_t)n);
}
// msvcr100's own function, past what is bound for the others
rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c
static rc_fn translated(const char *name) {
  rc_fn f = rc32_image_translated("msvcr100.dll", name);
  if (!f) rc_fail("w32: a translated msvcr100 export is missing", 0);
  return f;
}
// PURE(id, "export", the words it takes off the stack) { ... }: a function that only reads. 1: *v is its answer, 0: the
// call is msvcr100's, as it came. LP_NATIVE_EH=check asks msvcr100's too, whose answer stands, and logs what differs
static int check;
static void compare(rc_ctx *c, const char *name, int known, uint32_t v) {
  static long calls, bad, left;
  uint32_t self = (uint32_t)c->r[1], a[4] = {arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)};
  translated(name)(c);
  long n = __atomic_add_fetch(&calls, 1, __ATOMIC_RELAXED);
  if (!known) __atomic_fetch_add(&left, 1, __ATOMIC_RELAXED);
  uint32_t mask = name[2] == '8' || name[2] == '9' ? 0xff : 0xffffffffu;  // (a bool is al)
  if (known && (v ^ (uint32_t)c->r[0]) & mask && __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED) <= 50)
    fprintf(stderr, "lp: LP_NATIVE_EH=check: %s of 0x%x (0x%x, 0x%x, 0x%x, 0x%x): 0x%x, msvcr100's 0x%x\n", name, self, a[0],
            a[1], a[2], a[3], v, (uint32_t)c->r[0]);
  if (n == 1000 || !(n % 1000000))
    fprintf(stderr, "lp: LP_NATIVE_EH=check: %ld calls, %ld differ, %ld left to msvcr100\n", n, bad, left);
}
#define PURE(id, name, words)                       \
  static int n_##id(rc_ctx *c, uint32_t *v);        \
  static void x_##id(rc_ctx *c) {                   \
    uint32_t v = 0;                                 \
    W32_CRT_IN();                                   \
    int known = n_##id(c, &v);                      \
    W32_CRT_OUT();                                  \
    if (__builtin_expect(check, 0)) compare(c, name, known, v); \
    else if (known) done(c, v, words);              \
    else translated(name)(c);                       \
  }                                                 \
  static int n_##id(rc_ctx *c, uint32_t *v)

static uint32_t fs0(rc_ctx *c) { return ld(c->fs + RC32_TEB_SEH); }
static void set_fs0(rc_ctx *c, uint32_t v) { st(c->fs + RC32_TEB_SEH, v); }

static uint32_t terminate_at(void) { return rc32_image_export(rc32_image_base("msvcr100.dll"), "?terminate@@YAXXZ"); }

// The guard's words
enum { G_NEXT, G_HANDLER, G_FRAME, G_INFO, G_TRY, G_PREV, G_OBJ, G_THROW, G_ESP, G_WORDS };
static __thread uint32_t guard_top;  // the innermost catch that runs on this thread
static __thread int unwinding;       // destructors running for an exception: std::uncaught_exception
static uint32_t guard_cell;

typedef struct {
  uint32_t code, flags, obj, info;
  int cxx;
} exc;
static exc exc_of(uint32_t rec) {
  exc e = {ld(rec), ld(rec + 4), 0, 0, 0};
  if (e.code == CXX && ld(rec + 16) == 3 && ld(rec + 20) - MAGIC1 <= 2) {
    e.obj = ld(rec + 24);
    e.info = ld(rec + 28);
    e.cxx = 1;
  }
  return e;
}

static uint32_t funclet(rc_ctx *c, uint32_t f, uint32_t frame) {
  c->r[5] = frame + 12;  // the function's ebp
  return rc32_call(c, f, 0, 0, (uint32_t)c->r[1], (uint32_t)c->r[2], 0);
}

// Destructors run for an exception with a node of ours on the chain: an exception that leaves one ends the program
// (terminate), a longjmp out of one leaves the unwinding. A structured one passes. Nothing at all passes, and nothing is
// counted, for the copy that a handler takes by value and the end of an object whose handler is left by an exception.
// Its words: the link, the handler, whether destructors are counted, whether a structured exception ends the program too
static uint32_t inner_cell;
static void inner_handler(rc_ctx *c) {  // (a host cell: the return address is taken already)
  uint32_t esp = (uint32_t)c->r[4], rec = ld(esp), node = ld(esp + 4);
  if (ld(rec + 4) & UNWINDING) unwinding -= (int)ld(node + 8);
  else if (ld(rec) == CXX || ld(node + 12)) rc32_call(c, terminate_at(), 0, 0, 0, 0, 0);
  c->r[4] = esp;
  c->r[0] = 1;
}
static uint32_t inner_begin(rc_ctx *c, uint32_t counted, uint32_t any) {
  uint32_t esp = (uint32_t)c->r[4], node = (esp - 32) & ~15u;
  st(node, fs0(c));
  st(node + 4, inner_cell);
  st(node + 8, counted);
  st(node + 12, any);
  set_fs0(c, node);
  unwinding += (int)counted;
  c->r[4] = node - 16;
  return esp;
}
static void inner_end(rc_ctx *c, uint32_t esp) {
  uint32_t node = (esp - 32) & ~15u;
  unwinding -= (int)ld(node + 8);
  set_fs0(c, ld(node));
  c->r[4] = esp;
}

static void unwind_to(rc_ctx *c, uint32_t frame, uint32_t fi, int to) {
  uint32_t map = ld(fi + 8), esp = 0;
  int n = (int)ld(fi + 4), s = (int)ld(frame + 8);
  while (s != -1 && s != to) {
    if (s < 0 || s >= n) rc_fail("w32: a C++ frame with a state it has not", frame);
    int next = (int)ld(map + 8 * (uint32_t)s);
    uint32_t f = ld(map + 8 * (uint32_t)s + 4);
    st(frame + 8, (uint32_t)next);
    if (f) {
      if (!esp) esp = inner_begin(c, 1, 0);
      funclet(c, f, frame);
    }
    s = next;
  }
  if (esp) inner_end(c, esp);
  st(frame + 8, (uint32_t)s);
}

static uint32_t adjusted(uint32_t p, uint32_t ct) {  // p as the base the catchable type `ct` is
  int32_t m = (int32_t)ld(ct + 8), pd = (int32_t)ld(ct + 12), vd = (int32_t)ld(ct + 16);
  uint32_t q = p + (uint32_t)m;
  if (pd >= 0) q += (uint32_t)pd + ld(ld(p + (uint32_t)pd) + (uint32_t)vd);
  return q;
}

// the catchable type of the exception that handler h takes; 0 none; 1: "..."
static uint32_t match(const exc *e, uint32_t h) {
  uint32_t adj = ld(h), ty = ld(h + 4);
  if (!ty || !*(char *)RC32_H(ty + 8))
    // 0x40: "..." of C++ exceptions alone; the others' "..." leaves a breakpoint to the debugger
    return e->cxx || (!(adj & 0x40) && e->code != BREAKPOINT);
  if (!e->cxx) return 0;
  uint32_t at = ld(e->info), cta = ld(e->info + 12), n = ld(cta);
  for (uint32_t k = 1; k <= n; k++) {
    uint32_t ct = ld(cta + 4 * k), t = ld(ct + 4);
    if (t != ty && strcmp((char *)RC32_H(t + 8), (char *)RC32_H(ty + 8))) continue;
    if (ld(ct) & 2 && !(adj & 8)) continue;  // by reference alone
    if ((at & 7) & ~adj) continue;           // const, volatile, unaligned
    return ct;
  }
  return 0;
}

static void catch_object(rc_ctx *c, const exc *e, uint32_t h, uint32_t ct, uint32_t frame) {
  uint32_t disp = ld(h + 8), dst = frame + 12 + disp;
  if (ct == 1 || !disp || !ld(h + 4)) return;
  uint32_t props = ld(ct), size = ld(ct + 20), copy = ld(ct + 24);
  if (ld(h) & 8) {
    st(dst, adjusted(e->obj, ct));
  } else if (props & 1) {
    memmove(RC32_H(dst), RC32_H(e->obj), size);
    if (size == 4 && ld(dst)) st(dst, adjusted(ld(dst), ct));
  } else if (!copy) {
    memmove(RC32_H(dst), RC32_H(adjusted(e->obj, ct)), size);
  } else {
    uint32_t a[2] = {adjusted(e->obj, ct), 1};
    uint32_t esp = inner_begin(c, 0, 1);
    rc32_call(c, copy, a, props & 4 ? 2 : 1, dst, 0, 0);
    inner_end(c, esp);
  }
}

static int held(uint32_t obj, uint32_t from) {  // an outer catch still has it
  for (uint32_t g = from; g; g = ld(g + 4 * G_PREV))
    if (ld(g + 4 * G_OBJ) == obj) return 1;
  return 0;
}
static void destroy(rc_ctx *c, uint32_t obj, uint32_t info, int may_throw) {
  uint32_t f = info ? ld(info + 4) : 0;
  if (!f) return;
  uint32_t esp = may_throw ? 0 : inner_begin(c, 0, 1);
  rc32_call(c, f, 0, 0, obj, 0, 0);
  if (esp) inner_end(c, esp);
}

// Handler h (of try block t) takes the exception: does not return
static void catch_it(rc_ctx *c, uint32_t rec, const exc *e, uint32_t frame, uint32_t fi, uint32_t t, uint32_t h,
                     uint32_t ct, uint32_t target) {
  uint32_t try = ld(fi + 16) + 20 * t, esp = (uint32_t)c->r[4];
  catch_object(c, e, h, ct, frame);
  rc32_unwind(c, target, rec, 0);
  unwind_to(c, frame, fi, (int)ld(try));
  st(frame + 8, ld(try + 4) + 1);
  uint32_t g = (esp - 4 * G_WORDS - 32) & ~15u, obj = e->cxx ? e->obj : 0, info = e->cxx ? e->info : 0;
  uint32_t w[G_WORDS] = {target, guard_cell, frame, fi, t, guard_top, obj, info, ld(frame - 4)};
  memcpy(RC32_H(g), w, sizeof w);
  guard_top = g;
  set_fs0(c, g);
  c->r[4] = g - 16;
  uint32_t to = funclet(c, ld(h + 12), frame);
  st(frame - 4, w[G_ESP]);  // the esp the function goes on with: a body with a try block of its own has put its own there
  set_fs0(c, target);
  guard_top = w[G_PREV];
  if (e->cxx && !held(e->obj, guard_top)) destroy(c, e->obj, e->info, 1);
  c->r[0] = to;
  c->r[5] = frame + 12;
  c->r[4] = w[G_ESP];
  rc32_resume(c, to);
}

// One frame's turn at an exception. in: the try block whose catch body raised it, with `target` its guard; or -1, the frame
static void cxx_frame(rc_ctx *c, uint32_t rec, uint32_t frame, uint32_t fi, int in, uint32_t target) {
  exc e = exc_of(rec);
  if (e.code != CXX && e.code != LONGJUMP && ld(fi) == MAGIC3 && ld(fi + 32) & 1) return;  // /EHs: C++ exceptions alone
  if (e.flags & UNWINDING) {
    if (in < 0 && ld(fi + 4)) unwind_to(c, frame, fi, -1);
    return;
  }
  if (e.cxx && !e.info) return;
  uint32_t n = ld(fi + 12), tries = ld(fi + 16);
  int s = (int)ld(frame + 8);
  for (uint32_t t = 0; t < n; t++) {
    uint32_t try = tries + 20 * t;
    int lo = (int)ld(try), hi = (int)ld(try + 4);
    if (s < lo || s > hi) continue;
    if (in >= 0) {  // only those inside the catch's body
      uint32_t o = tries + 20 * (uint32_t)in;
      if (lo <= (int)ld(o + 4) || hi > (int)ld(o + 8)) continue;
    }
    uint32_t nh = ld(try + 12), hs = ld(try + 16);
    for (uint32_t k = 0; k < nh; k++) {
      uint32_t ct = match(&e, hs + 16 * k);
      if (ct) catch_it(c, rec, &e, frame, fi, t, hs + 16 * k, ct, target);
    }
  }
}

// The handlers: cdecl int(record, node, context, dispatcher); 1 is ExceptionContinueSearch
static void x_frame_handler(rc_ctx *c) {  // the FuncInfo in eax
  uint32_t fi = (uint32_t)c->r[0], frame = arg(c, 1);
  uint64_t keep[8];
  memcpy(keep, c->r, sizeof keep);
  if ((ld(fi) & 0x1fffffff) - MAGIC1 > 2) rc_fail("w32: no FuncInfo", fi);
  cxx_frame(c, arg(c, 0), frame, fi, -1, frame);
  memcpy(c->r, keep, sizeof keep);
  done(c, 1, 0);
}
static void guard_handler(rc_ctx *c) {  // (a host cell: the return address is taken already)
  uint32_t esp = (uint32_t)c->r[4], rec = ld(esp), g = ld(esp + 4);
  if (ld(rec + 4) & UNWINDING) {  // the catch's body is left by an exception or a jump
    exc e = exc_of(rec);
    uint32_t obj = ld(g + 4 * G_OBJ);
    guard_top = ld(g + 4 * G_PREV);
    st(ld(g + 4 * G_FRAME) - 4, ld(g + 4 * G_ESP));
    if (obj && !(e.cxx && e.obj == obj) && !held(obj, guard_top)) destroy(c, obj, ld(g + 4 * G_THROW), 0);
  } else {
    cxx_frame(c, rec, ld(g + 4 * G_FRAME), ld(g + 4 * G_INFO), (int)ld(g + 4 * G_TRY), g);
  }
  c->r[4] = esp;
  c->r[0] = 1;
}

static void x_throw(rc_ctx *c) {  // _CxxThrowException(object, ThrowInfo): stdcall
  uint32_t a[3] = {MAGIC1, arg(c, 0), arg(c, 1)};
  if (!a[2] && guard_top) {  // (with none caught it goes as it is, and nobody takes it)
    a[1] = ld(guard_top + 4 * G_OBJ);
    a[2] = ld(guard_top + 4 * G_THROW);
  }
  rc32_raise(c, CXX, NONCONT, 3, a);
  rc_fail("w32: a throw came back", 0);
}
static void x_uncaught(rc_ctx *c) { done(c, unwinding != 0, 0); }

// --- __except and __finally: _except_handler4_common(cookie, check, record, node, context, dispatcher) ---------------
// The node: the link, the handler, the scope table (with the cookie), the level; esp and the exception pointers below
// it, ebp 16 above. The table: four words of the cookies, then a level's outer one, its filter (none: a __finally) and
// its block.
static void seh_unwind(rc_ctx *c, uint32_t node, uint32_t tab, uint32_t stop) {
  uint32_t l;
  while ((l = ld(node + 12)) != stop && l != 0xfffffffeu) {
    uint32_t r = tab + 16 + 12 * l;
    st(node + 12, ld(r));
    if (!ld(r + 4)) funclet(c, ld(r + 8), node + 4);
  }
}
static void x_except4(rc_ctx *c) {
  uint32_t esp = (uint32_t)c->r[4], rec = arg(c, 2), node = arg(c, 3), tab = ld(node + 8) ^ ld(arg(c, 0));
  exc e = exc_of(rec);
  uint32_t verdict = 1;
  uint64_t keep[8];
  memcpy(keep, c->r, sizeof keep);
  if (e.flags & UNWINDING) {
    seh_unwind(c, node, tab, 0xfffffffeu);
  } else {
    uint32_t p = (esp - 32) & ~15u;
    st(p, rec);
    st(p + 4, arg(c, 4));
    st(node - 4, p);
    for (uint32_t l = ld(node + 12); l != 0xfffffffeu; l = ld(tab + 16 + 12 * l)) {
      uint32_t r = tab + 16 + 12 * l, f = ld(r + 4);
      if (!f) continue;
      c->r[4] = p - 16;
      int v = (int)funclet(c, f, node + 4);
      if (v < 0) {
        verdict = 0;
        break;
      }
      if (!v) continue;
      if (e.cxx) destroy(c, e.obj, e.info, 0);
      rc32_unwind(c, node, rec, 0);
      seh_unwind(c, node, tab, l);
      st(node + 12, ld(r));
      c->r[5] = node + 16;
      c->r[4] = ld(node - 8);
      rc32_resume(c, ld(r + 8));
    }
  }
  memcpy(c->r, keep, sizeof keep);
  done(c, verdict, 0);
}

// --- setjmp and longjmp: the 16 words of the 32-bit jmp_buf ------------------------------------------------------------
enum { J_EBP, J_EBX, J_EDI, J_ESI, J_ESP, J_EIP, J_NODE, J_LEVEL, J_COOKIE, J_UNWIND, J_DATA };
static void x_setjmp3(rc_ctx *c) {  // (jmp_buf, count, the unwinder, the level, its data...)
  uint32_t b = arg(c, 0), n = arg(c, 1), node = fs0(c);
  uint32_t w[J_DATA] = {(uint32_t)c->r[5], (uint32_t)c->r[3], (uint32_t)c->r[7], (uint32_t)c->r[6], (uint32_t)c->r[4],
                        ld((uint32_t)c->r[4]), node, node == 0xffffffffu ? node : ld(node + 12), 0x56433230u, 0};
  if (node == 0xffffffffu) n = 0;  // no frame to unwind: what the caller says of it isn't kept
  if (n) w[J_UNWIND] = arg(c, 2);
  if (n > 1) w[J_LEVEL] = arg(c, 3);
  memcpy(RC32_H(b), w, sizeof w);
  for (uint32_t k = 0; k + 2 < n && k < 6; k++) st(b + 4 * (J_DATA + k), arg(c, 4 + (int)k));
  done(c, 0, 0);
}
static void x_longjmp(rc_ctx *c) {
  uint32_t b = arg(c, 0), v = arg(c, 1), node = ld(b + 4 * J_NODE);
  if (fs0(c) != node) {  // the frames left unwind, C++ ones too
    uint32_t rec = ((uint32_t)c->r[4] - 96) & ~15u;
    memset(RC32_H(rec), 0, 80);
    st(rec, LONGJUMP);
    c->r[4] = rec - 16;
    rc32_unwind(c, node, rec, 0);
  }
  if (node != 0xffffffffu && node && ld(b + 4 * J_COOKIE) == 0x56433230u && ld(b + 4 * J_UNWIND))
    rc32_call(c, ld(b + 4 * J_UNWIND), &b, 1, 0, 0, 0);
  c->r[5] = ld(b + 4 * J_EBP);
  c->r[3] = ld(b + 4 * J_EBX);
  c->r[7] = ld(b + 4 * J_EDI);
  c->r[6] = ld(b + 4 * J_ESI);
  c->r[4] = ld(b + 4 * J_ESP) + 4;
  c->r[0] = v ? v : 1;
  rc32_resume(c, ld(b + 4 * J_EIP));
}

// --- std::exception: {the table of its functions, the text, whether it is the object's own copy}; thiscall -------------
// Microsoft's flag is one byte, and the three after it are nothing's; Wine's is a whole word, which its functions read
// (the table leads to them). So a word is written, and a byte read.
static uint32_t exception_table;  // std::exception's virtual functions, msvcr100's: x_exc0 has them from its own constructor
static uint32_t copy_text(uint32_t s) {
  uint32_t n = s ? (uint32_t)strlen((char *)RC32_H(s)) + 1 : 0, p = n ? w32_heap_get(n, 0) : 0;
  if (p) memcpy(RC32_H(p), RC32_H(s), n);
  return p;
}
// The table is in no list of what the DLL has for others: the translated constructor, run once, puts it into an object
static void find_table(rc_ctx *c) {
  if (__atomic_load_n(&exception_table, __ATOMIC_RELAXED)) return;
  rc_ctx was = *c;
  uint32_t esp = (uint32_t)c->r[4], o = (esp - 64) & ~15u;
  st(o - 4, 0);
  c->r[4] = o - 4;
  c->r[1] = o;
  translated("??0exception@std@@QAE@XZ")(c);
  *c = was;
  __atomic_store_n(&exception_table, ld(o), __ATOMIC_RELAXED);
}
static void make(rc_ctx *c, uint32_t text, int own, int nargs) {
  uint32_t o = (uint32_t)c->r[1];
  find_table(c);
  W32_CRT_IN();
  st(o, exception_table);
  st(o + 4, own ? copy_text(text) : text);
  st(o + 8, own && ld(o + 4));  // (no memory: no text and nothing to give back)
  W32_CRT_OUT();
  done(c, o, nargs);
}
static void x_exc0(rc_ctx *c) { make(c, 0, 0, 0); }
static void x_exc_s(rc_ctx *c) { make(c, ld(arg(c, 0)), 1, 1); }     // (const char *const &)
static void x_exc_si(rc_ctx *c) { make(c, ld(arg(c, 0)), 0, 2); }    // (const char *const &, int): not copied
static void x_exc_copy(rc_ctx *c) {
  uint32_t from = arg(c, 0);
  make(c, ld(from + 4), *(uint8_t *)RC32_H(from + 8) != 0, 1);
}
static void x_exc_end(rc_ctx *c) {
  uint32_t o = (uint32_t)c->r[1];
  find_table(c);
  st(o, exception_table);
  if (*(uint8_t *)RC32_H(o + 8)) w32_heap_free(ld(o + 4));
  done(c, (uint32_t)c->r[0], 0);
}
static uint32_t unknown;  // the text of an exception without one
static void x_exc_what(rc_ctx *c) {
  uint32_t t = ld((uint32_t)c->r[1] + 4);
  done(c, t ? t : unknown, 0);
}
// --- types: {the table of type_info, the name for people once it was asked for, the decorated name} ----------------------
static int one_type(uint32_t a, uint32_t b) { return a == b || !strcmp((char *)RC32_H(a + 8), (char *)RC32_H(b + 8)); }
PURE(ti_eq, "??8type_info@@QBE_NABV0@@Z", 1) {  // (the names from their second character on: the first is always a dot)
  *v = !strcmp((char *)RC32_H((uint32_t)c->r[1] + 9), (char *)RC32_H(arg(c, 0) + 9));
  return 1;
}
PURE(ti_ne, "??9type_info@@QBE_NABV0@@Z", 1) { return n_ti_eq(c, v) && (*v ^= 1, 1); }
PURE(ti_name, "?_name_internal_method@type_info@@QBEPBDPAU__type_info_node@@@Z", 1) {
  return (*v = ld((uint32_t)c->r[1] + 4)) != 0;  // made before; the first time msvcr100 undecorates it and lists it
}
static void x_ti_end(rc_ctx *c) {  // nobody asked for the name: nothing to give back
  if (ld((uint32_t)c->r[1] + 4)) translated("?_type_info_dtor_internal_method@type_info@@QAEXXZ")(c);
  else done(c, (uint32_t)c->r[0], 0);
}

// __RTDynamicCast(object, its table's place in the class it is known as, that class, the class asked for, whether a
// reference). What the tables of a class say is no secret, as every compiler for Windows writes them (clang:
// lib/CodeGen/MicrosoftCXXABI.cpp): before an object's virtual functions the word that leads to its locator {0, where in
// the object this table is, the same for a base that moves, the type, the hierarchy}; a hierarchy is {0, 1: more than one
// base, 2: virtual ones, how many classes, their list}, with the class itself first and each base followed by its own; a
// class of the list is {type, how many of the next are its bases, three words that say where it lies, flags, its own
// hierarchy}. The flag 8: not reached by public bases alone from the class whose list it is; 0x40: the last word is there.
//
// The answer is C++'s: the class asked for around this very base, when that is reached by public bases; else the only one
// of its kind in the whole object, when both can be seen from there. In a hierarchy of single bases msvcr100 looks no
// further than around the base, and not at the base itself. Wine's msvcr100 takes the first class of the type, hidden
// or not, one of several or not; this answers as Microsoft's does (pair_cases.cpp, "casts, more").
//
// 1: *v is the answer. 0: the call is msvcr100's: a reference that can't be cast, which throws, or tables of another kind.
static uint32_t place(uint32_t whole, uint32_t base) {
  int32_t m = (int32_t)ld(base + 8), p = (int32_t)ld(base + 12), k = (int32_t)ld(base + 16);
  return whole + (uint32_t)m + (p < 0 ? 0 : (uint32_t)p + ld(ld(whole + (uint32_t)p) + (uint32_t)k));
}
static inline uint32_t entry(uint32_t list, uint32_t k) { return ld(list + 4 * k); }
// Whether class j of the list is reached from class i, which has it, by public bases: what the list of i's own says
static int open_to(uint32_t list, uint32_t i, uint32_t j) {
  uint32_t own = i ? ld(ld(entry(list, i) + 24) + 12) : list;
  return !(ld(entry(own, j - i) + 20) & 8);
}
PURE(cast, "__RTDynamicCast", 0) {
  uint32_t o = arg(c, 0), from = arg(c, 2), to = arg(c, 3);
  *v = 0;
  if (!o) return 1;
  uint32_t loc = ld(ld(o) - 4);
  if (!loc || ld(loc)) return 0;
  uint32_t h = ld(loc + 16), n = ld(h + 8), list = ld(h + 12), found = 0;
  uint32_t whole = o - ld(loc + 4) - (ld(loc + 8) ? ld(o - ld(loc + 8)) : 0), at = o - arg(c, 1);
  int single = !(ld(h + 4) & 3), seen = 0, several = 0, shown = 0, twice = 0;
  for (uint32_t i = 0; i < n; i++) {
    uint32_t t = entry(list, i);
    if (!one_type(ld(t), to)) continue;
    uint32_t end = i + ld(t + 4), here = place(whole, t);
    if (!(ld(t + 20) & 0x40)) return 0;
    for (uint32_t j = i + (uint32_t)single; j <= end && j < n; j++) {
      uint32_t s = entry(list, j);
      int open = open_to(list, i, j);
      if (single && !open) break;  // (a chain: what is behind a hidden base is hidden, a virtual one too)
      if (!open || !one_type(ld(s), from) || (!single && place(whole, s) != at)) continue;
      twice |= *v && *v != here;  // (a virtual base that two of them share)
      *v = here;
    }
    several |= found && found != here;
    found = here;
    seen |= open_to(list, 0, i);
  }
  if (twice) *v = 0;
  if (!*v && found && seen && !several && !single)
    for (uint32_t i = 0; i < n && !shown; i++) {
      uint32_t s = entry(list, i);
      shown = one_type(ld(s), from) && place(whole, s) == at && open_to(list, 0, i);
    }
  if (shown) *v = found;
  return *v || !arg(c, 4);
}

// --- the end of a program ------------------------------------------------------------------------------------------------
// main's __except asks what to do about an exception: a handler of signal() for the ones that C has a signal for, which
// msvcr100 keeps; the system for the others
static void x_xcpt(rc_ctx *c) {
  static rc_fn system;
  uint32_t code = arg(c, 0), a = arg(c, 1), esp = (uint32_t)c->r[4];
  if (code == 0xc0000005u || code == 0xc000001du || code == 0xc0000096u || code - 0xc000008du < 7 ||
      code - 0xc00002b4u < 2) {
    translated("_XcptFilter")(c);
    return;
  }
  if (!system) system = w32_import("kernel32.dll!UnhandledExceptionFilter");
  st(esp - 4, a);
  c->r[4] = esp - 4;
  system(c);
  c->r[4] = esp;
  done(c, (uint32_t)c->r[0], 0);
}
static void x_hook(rc_ctx *c) { done(c, (uint32_t)c->r[0], 0); }  // _crt_debugger_hook: a place for a debugger to stop at

static const struct { const char *name; rc_fn fn; } fns[] = {
    {"_CxxThrowException", x_throw}, {"__CxxFrameHandler", x_frame_handler}, {"__CxxFrameHandler2", x_frame_handler},
    {"__CxxFrameHandler3", x_frame_handler}, {"__uncaught_exception", x_uncaught},
    {"_except_handler4_common", x_except4}, {"_setjmp3", x_setjmp3}, {"longjmp", x_longjmp},
    {"??0exception@std@@QAE@XZ", x_exc0}, {"??0exception@std@@QAE@ABQBD@Z", x_exc_s},
    {"??0exception@std@@QAE@ABQBDH@Z", x_exc_si}, {"??0exception@std@@QAE@ABV01@@Z", x_exc_copy},
    {"??1__non_rtti_object@std@@UAE@XZ", x_exc_end}, {"??1exception@std@@UAE@XZ", x_exc_end},
    {"?what@exception@std@@UBEPBDXZ", x_exc_what},
    {"??8type_info@@QBE_NABV0@@Z", x_ti_eq}, {"??9type_info@@QBE_NABV0@@Z", x_ti_ne},
    {"?_name_internal_method@type_info@@QBEPBDPAU__type_info_node@@@Z", x_ti_name},
    {"?_type_info_dtor_internal_method@type_info@@QAEXXZ", x_ti_end}, {"__RTDynamicCast", x_cast},
    {"_XcptFilter", x_xcpt}, {"_crt_debugger_hook", x_hook},
};

int w32_crteh_register(void) {
  const char *e = getenv("LP_NATIVE_EH");
#ifdef __APPLE__
  int on = e && *e && *e != '0';  // not run on a Mac yet
#else
  int on = !e || *e != '0';
#endif
  if (!on) {
    fprintf(stderr, "lp: msvcr100's exceptions run translated (LP_NATIVE_EH)\n");
    return 0;
  }
  if ((check = e && !strcmp(e, "check")))
    fprintf(stderr, "lp: LP_NATIVE_EH=check: msvcr100's casts and types run beside the native ones\n");
  guard_cell = w32_proc_cell("catch guard", guard_handler);
  inner_cell = w32_proc_cell("destructors' guard", inner_handler);
  unknown = w32_gstr("Unknown exception");
  int n = 0;
  for (size_t k = 0; k < sizeof fns / sizeof fns[0]; k++)
    if (rc32_image_export(rc32_image_base("msvcr100.dll"), fns[k].name))  // (Wine's has the names that are asked for)
      n += !rc32_override_add("msvcr100.dll", fns[k].name, fns[k].fn);
  return n;
}
