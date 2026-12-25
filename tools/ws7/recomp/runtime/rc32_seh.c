// 32-bit guests: frame-based structured exception handling (rc32.h).
//
// x86 SEH is a chain of EXCEPTION_REGISTRATION_RECORDs {next, handler} on the guest stack,
// headed by FS:[0]. RaiseException builds an EXCEPTION_RECORD and a CONTEXT and calls each
// handler in turn (cdecl: record, frame, context, dispatcher context) until one returns
// ExceptionContinueExecution or does not return. The CRT's handlers (_except_handler3/4,
// __CxxFrameHandler3) that find a matching __except / catch call RtlUnwind, which calls the
// handlers of the inner frames again with EXCEPTION_UNWINDING and unlinks them, and then jump
// to the handler code or catch continuation inside the function that owns the frame.
//
// That jump is the part a static translation needs help with: its target is the middle of a
// translated function, whose generated frame is somewhere down the host stack. Such targets
// are known when translating (resume points: xlat/x86_32.py), and a function with resume
// points registers its host frame at entry (rc32_resume_enter, a jmp_buf per invocation). An
// indirect jump to an address that is no function then lands in rc32_resume_try, which picks
// the newest live invocation that has the address as a resume point and whose frame is above
// the target esp, and longjmps there: the generated code reloads every register from rc_ctx and
// jumps to the label. The host frames in between (the CRT handlers, the dispatcher, the
// function that raised) are dropped, as their guest frames are.
#include <dlfcn.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

#include "rc32.h"

#define EXCEPTION_NONCONTINUABLE 1
#define EXCEPTION_UNWINDING 2
#define EXCEPTION_EXIT_UNWIND 4
#define STATUS_UNWIND 0xc0000027u
#define END_OF_CHAIN 0xffffffffu
#define DISPATCH_FRAME 0xfffffff8u  // the handler of call_handler's frame: never called
#define CONTEXT_SIZE 0x2cc
#define CONTEXT_FULL 0x1003fu  // CONTEXT_i386 | CONTROL | INTEGER | SEGMENTS | FLOATING_POINT | DEBUG

// CONTEXT offsets (x86)
enum { CX_EDI = 0x9c, CX_ESI = 0xa0, CX_EBX = 0xa4, CX_EDX = 0xa8, CX_ECX = 0xac, CX_EAX = 0xb0,
       CX_EBP = 0xb4, CX_EIP = 0xb8, CX_EFLAGS = 0xc0, CX_ESP = 0xc4 };

static uint32_t ld32(uint32_t g) { uint32_t v; memcpy(&v, rc_mem + g, 4); return v; }
static void st32(uint32_t g, uint32_t v) { memcpy(rc_mem + g, &v, 4); }

static void ctx_save(const rc_ctx *c, uint32_t cx, uint32_t esp_after) {
  memset(rc_mem + cx, 0, CONTEXT_SIZE);
  st32(cx, CONTEXT_FULL);
  static const int off[8] = {CX_EAX, CX_ECX, CX_EDX, CX_EBX, CX_ESP, CX_EBP, CX_ESI, CX_EDI};
  for (int k = 0; k < 8; k++) st32(cx + off[k], (uint32_t)c->r[k]);
  st32(cx + CX_ESP, esp_after);
  st32(cx + CX_EFLAGS, 0x202);
}
static void ctx_load(rc_ctx *c, uint32_t cx) {
  static const int off[8] = {CX_EAX, CX_ECX, CX_EDX, CX_EBX, CX_ESP, CX_EBP, CX_ESI, CX_EDI};
  for (int k = 0; k < 8; k++) c->r[k] = ld32(cx + off[k]);
}

// One handler call, as ntdll's ExecuteHandler makes it: with a frame of the dispatcher's on top of the
// chain while the handler runs. The CRT counts on it: _UnwindNestedFrames saves the chain's head, unwinds
// and sets saved->next to what is left, which without this frame would be the target frame itself,
// linked to itself for good.
static uint32_t call_handler(rc_ctx *c, uint32_t handler, uint32_t rec, uint32_t node, uint32_t cx) {
  uint32_t reg = (cx - 32) & ~15u;
  st32(reg, ld32(c->fs + RC32_TEB_SEH));
  st32(reg + 4, DISPATCH_FRAME);
  st32(c->fs + RC32_TEB_SEH, reg);
  c->r[4] = (cx - 64) & ~15u;
  st32(reg + 8, 0);
  // reg + 8: the dispatcher's word, which msvcr100's _unwind_handler4 writes where one unwinding meets another
  uint32_t a[4] = {rec, node, cx, reg + 8};
  uint32_t r = rc32_call(c, handler, a, 4, (uint32_t)c->r[1], (uint32_t)c->r[2], 0);
  st32(c->fs + RC32_TEB_SEH, ld32(reg));
  return r;
}

// The return addresses of the host's frames, from the one at fp on, by their frame pointers (at most max of them, into
// out; how many). Only as far as the pointers stay in this thread's own stack: the translated game's code is compiled
// without them on Linux and leaves anything in the register, the guest window's base too, whose first page is no memory.
// Not declared in rc32.h, whose text the translated code is built from: a log's and a profile's (win32_dispatch.c).
int rc32_host_frames(void **fp, void **out, int max);
int rc32_host_frames(void **fp, void **out, int max) {
  static __thread void **end;  // of the stack
  if (!end) {
#ifdef __APPLE__
    end = pthread_get_stackaddr_np(pthread_self());
#else
    pthread_attr_t a;
    void *lo = 0;
    size_t size = 0;
    if (!pthread_getattr_np(pthread_self(), &a)) {
      pthread_attr_getstack(&a, &lo, &size);
      pthread_attr_destroy(&a);
    }
    end = (void **)((char *)lo + size);
#endif
  }
  int n = 0;
  while (n < max) {
    void **up = fp[0];
    out[n++] = fp[1];
    if (up <= fp || up >= end || end - up < 2 || ((uintptr_t)up & (sizeof up - 1))) break;
    fp = up;
  }
  return n;
}

// RC32_LOG_RAISE=N: log the first N exceptions raised (code, a C++ exception's type, the raiser)
// and the first N resumes (a longjmp, or the jump to an __except block or catch continuation)
static int log_max(void) {
  static int max = -1;
  if (max < 0) {
    const char *e = getenv("RC32_LOG_RAISE");
    max = e ? atoi(e) : 0;
  }
  return max;
}
static int log_resume(void) {
  static int n;
  return __atomic_fetch_add(&n, 1, __ATOMIC_RELAXED) < log_max();
}
static void log_raise(rc_ctx *c, uint32_t code, uint32_t nargs, const uint32_t *args) {
  static int n;
  if (__atomic_fetch_add(&n, 1, __ATOMIC_RELAXED) >= log_max()) return;
  char type[96] = "";
  if (code == 0xe06d7363u && nargs >= 3 && args[2]) {  // MSVC C++: ThrowInfo -> first catchable type
    uint32_t cta = ld32(args[2] + 12), ct = cta ? ld32(cta + 4) : 0, td = ct ? ld32(ct + 4) : 0;
    if (td) snprintf(type, sizeof type, " %.80s", (const char *)(rc_mem + td + 8));
  }
  fprintf(stderr, "rc32: raise 0x%08x%s tid %x esp 0x%x, guest stack:", code, type, ld32(c->fs + 0x24),
          (uint32_t)c->r[4]);
  for (int k = 0; k < 12; k++) fprintf(stderr, " %x", ld32((uint32_t)c->r[4] + 4 * k));
  fprintf(stderr, "\n  host:");
  void *at[14];
  for (int k = 0, m = rc32_host_frames(__builtin_frame_address(0), at, 14); k < m; k++) fprintf(stderr, " %p", at[k]);
  Dl_info di;
  if (dladdr((void *)log_raise, &di)) fprintf(stderr, " (image at %p)", di.dli_fbase);
  fprintf(stderr, "\n");
}

void rc32_raise(rc_ctx *c, uint32_t code, uint32_t flags, uint32_t nargs, const uint32_t *args) {
  log_raise(c, code, nargs, args);
  if (rc32_note) rc32_note(RC32_NOTE_RAISE, 0);
  uint32_t esp_after = (uint32_t)c->r[4];
  // the records live below the raiser's stack; the handlers run below them
  uint32_t rec = (esp_after - 0x100) & ~15u, cx = (rec - CONTEXT_SIZE - 16) & ~15u;
  if (nargs > 15) nargs = 15;
  memset(rc_mem + rec, 0, 80);
  st32(rec, code);
  st32(rec + 4, flags & EXCEPTION_NONCONTINUABLE);
  st32(rec + 16, nargs);
  for (uint32_t k = 0; k < nargs; k++) st32(rec + 20 + 4 * k, args[k]);
  ctx_save(c, cx, esp_after);
  uint32_t node = ld32(c->fs + RC32_TEB_SEH);
  while (node != END_OF_CHAIN && node) {
    uint32_t handler = ld32(node + 4);
    uint32_t r = handler == DISPATCH_FRAME ? 1 : call_handler(c, handler, rec, node, cx);
    if (r == 0) {  // ExceptionContinueExecution
      if (flags & EXCEPTION_NONCONTINUABLE) rc_fail("rc32: continue after a noncontinuable exception", code);
      ctx_load(c, cx);
      return;
    }
    node = ld32(node);  // ExceptionContinueSearch (nested/collided are searched on too)
  }
  fprintf(stderr, "rc32: unhandled exception 0x%08x\n", code);
  rc_fail("unhandled guest exception", code);
}

void rc32_unwind(rc_ctx *c, uint32_t target_frame, uint32_t record, uint32_t retval) {
  uint32_t esp = (uint32_t)c->r[4];
  uint32_t rec = (esp - 0x100) & ~15u, cx = (rec - CONTEXT_SIZE - 16) & ~15u;
  if (!record) {
    record = rec;
    memset(rc_mem + rec, 0, 80);
    st32(rec, STATUS_UNWIND);
  }
  st32(record + 4, ld32(record + 4) | EXCEPTION_UNWINDING | (target_frame ? 0 : EXCEPTION_EXIT_UNWIND));
  ctx_save(c, cx, esp);
  uint32_t node = ld32(c->fs + RC32_TEB_SEH);
  while (node != END_OF_CHAIN && node && node != target_frame) {
    uint32_t handler = ld32(node + 4);
    if (handler != DISPATCH_FRAME) call_handler(c, handler, record, node, cx);
    node = ld32(node);
    st32(c->fs + RC32_TEB_SEH, node);
  }
  ctx_load(c, cx);
  c->r[0] = retval;
}

// --- resume points ------------------------------------------------------------
#define NRES 1024
struct rc32_resume_rec {
  jmp_buf jb;
  uint32_t func, esp, ip;
  const uint32_t *ips;
  int n;
};
static __thread struct rc32_resume_rec res[NRES];
static __thread int ntop;

rc32_resume_rec *rc32_resume_enter(rc_ctx *c, uint32_t func, const uint32_t *ips, int nips) {
  if (ntop == NRES) rc_fail("rc32: too many nested functions with resume points", func);
  rc32_resume_rec *r = &res[ntop++];
  r->func = func;
  r->esp = (uint32_t)c->r[4];
  r->ips = ips;
  r->n = nips;
  r->ip = 0;
  return r;
}
void rc32_resume_leave(rc_ctx *c, rc32_resume_rec *r) {
  (void)c;
  int k = (int)(r - res);
  if (k >= 0 && k < ntop) ntop = k;
}
void *rc32_resume_jb(rc32_resume_rec *r) { return r->jb; }
uint32_t rc32_resume_ip(rc32_resume_rec *r) { return r->ip; }

void rc32_resume_try(rc_ctx *c, uint32_t ip) {
  uint32_t esp = (uint32_t)c->r[4];
  for (int k = ntop - 1; k >= 0; k--) {
    rc32_resume_rec *r = &res[k];
    if (r->esp < esp) continue;  // a frame below the target: being unwound (a catch funclet's own esp can be the target)
    for (int j = 0; j < r->n; j++) {
      if (r->ips[j] == ip) {
        if (log_resume()) fprintf(stderr, "rc32: resume at 0x%x in F_%x, esp 0x%x\n", ip, r->func, esp);
        ntop = k + 1;
        r->ip = ip;
        _longjmp(r->jb, 1);
      }
    }
  }
}

_Noreturn void rc32_resume(rc_ctx *c, uint32_t ip) {
  rc32_resume_try(c, ip);
  rc_fail("rc32: no live frame has this resume point", ip);
}

// --- the imports this file implements (gen_image_pe.py: builtin thunks) ------------
// RaiseException(code, flags, nargs, args): stdcall
void rc32_imp_RaiseException(rc_ctx *c) {
  uint32_t esp = (uint32_t)c->r[4];
  uint32_t code = ld32(esp), flags = ld32(esp + 4), n = ld32(esp + 8), pa = ld32(esp + 12), a[15];
  if (n > 15) n = 15;
  for (uint32_t k = 0; k < n; k++) a[k] = pa ? ld32(pa + 4 * k) : 0;
  c->r[4] = esp + 16;  // the registers of a continued exception are those after the call
  rc32_raise(c, code, flags, n, a);
}
// RtlUnwind(TargetFrame, TargetIp, ExceptionRecord, ReturnValue): stdcall
void rc32_imp_RtlUnwind(rc_ctx *c) {
  uint32_t esp = (uint32_t)c->r[4];
  uint32_t frame = ld32(esp), rec = ld32(esp + 8), val = ld32(esp + 12);
  uint64_t keep[8];
  memcpy(keep, c->r, sizeof keep);
  rc32_unwind(c, frame, rec, val);
  // RtlUnwind keeps the caller's registers (but eax), whatever the handlers did
  memcpy(c->r, keep, sizeof keep);
  c->r[0] = val;
  c->r[4] = esp + 16;
}

// Drop every resume record of this thread (a test runner, after a case that faulted).
void rc32_resume_reset(void) { ntop = 0; }
