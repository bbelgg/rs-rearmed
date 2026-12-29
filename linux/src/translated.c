// rsl.h's loader on arm64 Linux, where the Mac game's x86-64 code can't run as it is: its translation runs in its
// place, on the recompiler's 64-bit runtime (tools/ws7/recomp/runtime), as the Mac's arm64 app runs it. In place of
// loader.c and patch.c, x86-64's (docs/linux/ARM64.md):
//
//   - the image is mapped and bound by the runtime (rc_image.c, at its own address when that is free, so rc_slide is
//     0), and every import is answered here from the same table as on x86-64 (imports.c, linux/darwin-imports.tsv),
//     in the same order: the Darwin layer, the host's own, the project's libraries, a no-access trap for the rest.
//     The translation's thunks call whatever a slot holds, so they know none of those names;
//   - the initializers and the game's calls go through the runtime (rc_call_guest), on the big native stack the
//     Mac's main thread has by its link (the app's seam, rcapp_on_big_stack);
//   - the override modules, the built-in fixes and the hook points are in the translation already (the skip lists the
//     game's translation was made with, linux/mac/mac.mk's modules.txt), and the edits and mid points too: nothing is
//     written into the game's code, which is never run, and is made read only once the start is done;
//   - the videos are the project's library's, as on x86-64. The game's own, RAD's, is x86-64 code too: a build that was
//     asked for it (RS_BUILD_BINK=1) has it translated beside the game (tools/ws7/recomp/library), and with
//     RS_NATIVE_BINK=0 the runtime loads it from the same file as on x86-64, libBink2Macx64.dylib beside the image; with
//     neither library the game's calls get the layer's no_video;
//   - a fault is reported with arm64's registers, and an import with no answer is named as on x86-64.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE  // (compat/rs_linux.h defines it too)
#endif
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <mach-o/loader.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>

#include "rc.h"
#include "rc_mid.h"
#include "rc_rt.h"
#include "../../tools/ws7/recomp/library/rc_library.h"
#include "rc_hook.h"
#include "rsl.h"
#include "mac_overrides.h"  // RSL_MAC_OVERRIDES: the game functions the program's override modules stand in for

#if !defined(__aarch64__)
#error "translated.c is arm64's: on x86-64 the game's code runs as it is (loader.c, patch.c)"
#endif

#ifdef __ANDROID__
#include "rs_android.h"
#define sigdescr_np strsignal  // bionic's, a constant too for the signals reported here
#endif

void rcapp_on_big_stack(void (*fn)(void *), void *arg);  // tools/ws7/recomp/app/seam_platform.c

// The translation's tables (gen_image.py), with the runtime's defaults where a build has none (rc_hook.c, rc_mid.c)
extern const int rc_hook_npoints;
extern const rc_mid_name rc_target_mids[];
extern const rc_edit_name rc_target_edits[];

static rsl_info g_info;
static const uint64_t *g_inits;  // __mod_init_func, in the image's memory
static int g_ninits;
static volatile int g_running = -1;  // the initializer being run
static int g_survey;                 // rsl_survey: an unanswered function is noted and returns 0
// For rsl_protect_code: the image's sections of instructions, in the segments the file runs
#define MAX_CODE 32
static struct {
  uint64_t lo, hi;
} g_code[MAX_CODE];
static int g_ncode;

static int fail(const char *path, const char *why) {
  fprintf(stderr, "[rs-rearmed] %s: %s\n", path, why);
  return -1;
}

// BinkSetIO for the project's library. That one calls the function it is given, and the first seven fields of the reader
// the function fills in (shims/bink/bink2_abi.h): the game's code, so both go through the runtime. (On the Mac this
// call's thunk does it, gen_thunks.py's HOOKS; here the thunk is rc_slot_call's, whose slot holds this.)
void *rc_tramp_get_fixfn(uint64_t fn, int nfields);
static void bink_set_io(uint64_t open) {
  static void (*set)(void *);
  if (!set) set = (void (*)(void *))(uintptr_t)rsl_shim_function(RSL_BINK, "_BinkSetIO");
  set(rc_tramp_get_fixfn(open, 7));
}

// The runtime's question for each of the image's binds (rc_image.c): DYLIB is the load command's path of the library
// the bind names, or NULL where it names none (the operators new and delete, weak); NAME the Mach-O name, as the table
// writes it ("_stat$INODE64"); LAZY whether the slot is a lazy pointer, a call's. RAD's library's binds are asked for
// before the image's, the same way (rc_library_binding). Always an answer: an import with none gets a no-access address
// of its own, which its first call or read is named by (on_fault).
void *rc_image_bind(const char *dylib, const char *name, int lazy) {
  static struct {
    const char *path, *library;
  } seen[64];  // the table's name of each library (the runtime keeps one copy of each path)
  static int nseen;
  const char *library = "?";
  if (dylib) {
    int i = 0;
    while (i < nseen && seen[i].path != dylib) i++;
    if (i < nseen) library = seen[i].library;
    else {
      library = rsl_library_name(dylib);
      if (nseen < 64) seen[nseen].path = dylib, seen[nseen++].library = library;
    }
  }
  const rsl_import *im = rsl_answer(rc_library_binding ? RSL_BY_BINK : RSL_BY_GAME, library, name, lazy);
  if (im->how == RSL_SHIM && !strcmp(name, "_BinkSetIO")) return (void *)bink_set_io;
  return (void *)(uintptr_t)im->at;
}

void *rsl_bink_symbol(const char *name) { return (void *)(uintptr_t)rc_library_symbol(name); }  // (its guest address)

// RAD's library, as the runtime left it: where it is, or a line on why the game has no videos.
static void note_bink(const char *path) {
  if (rsl_bink_native()) return;
  switch (rc_library_state) {
    case RC_LIBRARY_LOADED:
      g_info.bink_lo = RC_A(rc_library_bink.base), g_info.bink_hi = g_info.bink_lo + rc_library_bink.size;
      g_info.bink_exports = rc_library_bink.nexports;
      break;
    case RC_LIBRARY_NO_FILE:
      printf("the game's Bink library: not beside the image (%s), so no videos" NO_VIDEOS, path);
      break;
    case RC_LIBRARY_OTHER_FILE:
      printf("the game's Bink library: %s is not the one this program was built with, so no videos" NO_VIDEOS, path);
      break;
    default:
      printf("the game's Bink library: this program was built without it, so no videos" NO_VIDEOS);
  }
}

int rsl_initializers_with_unwind(void) { return 0; }  // (no unwind tables are registered: the game's code isn't run)

void rsl_direct_image(uint64_t lo, uint64_t hi) { (void)lo, (void)hi; }  // (the runtime's rc_img_lo, rc_img_hi)

void rsl_survey(int on) { g_survey = on; }

// --- faults ---------------------------------------------------------------------------------------------------
// What the report says, made on the stack and written at once (loader.c's reasons: no malloc in a fault)
__attribute__((format(printf, 1, 2))) static void say(const char *format, ...) {
  char text[4096];
  va_list ap;
  va_start(ap, format);
  int n = vsnprintf(text, sizeof text, format, ap);
  va_end(ap);
  if (n > (int)sizeof text - 1) n = (int)sizeof text - 1;
  if (n > 0) {
    ssize_t done = write(2, text, (size_t)n);  // a report that can't be written is lost
    (void)done;
  }
}

// Eight bytes of the process's memory, or 0 where they can't be read: through the kernel, which fails a bad address.
// qemu-user has no process_vm_readv: there through a pipe of the report's own (watch_faults), which fails one too.
static int g_peek[2] = {-1, -1};
static int peek(uint64_t at, uint64_t *v) {
  struct iovec mine = {v, 8}, theirs = {(void *)(uintptr_t)at, 8};
  int saved = errno, ok;
  ssize_t n = process_vm_readv(getpid(), &mine, 1, &theirs, 1, 0);
  if (n < 0 && errno == ENOSYS && g_peek[0] >= 0)
    ok = write(g_peek[1], (const void *)(uintptr_t)at, 8) == 8 && read(g_peek[0], v, 8) == 8;
  else ok = n == 8;
  errno = saved;
  return ok;
}

// Where an address is: the game's image or its Bink library (a guest address, its translation's F_<address>), the
// program or a library of the process (and the nearest name it exports: a translated function's F_ or thunk's I_
// name), or none.
static void say_where(const char *what, uint64_t a) {
  Dl_info w;
  if (a >= g_info.lo && a < g_info.hi)
    say("[rs-rearmed]   %s 0x%llx (the game's image)\n", what, (unsigned long long)(a - rc_slide));
  else if (a >= g_info.bink_lo && a < g_info.bink_hi)
    say("[rs-rearmed]   %s 0x%llx (libBink2Macx64.dylib at +0x%llx)\n", what, (unsigned long long)(a - rc_slide),
        (unsigned long long)(a - g_info.bink_lo));
  else if (dladdr((void *)(uintptr_t)a, &w) && w.dli_fname) {
    const char *base = strrchr(w.dli_fname, '/');
    say("[rs-rearmed]   %s 0x%llx (%s at +0x%llx", what, (unsigned long long)a, base ? base + 1 : w.dli_fname,
        (unsigned long long)(a - (uint64_t)(uintptr_t)w.dli_fbase));
    if (w.dli_sname) say(", %s + 0x%llx", w.dli_sname, (unsigned long long)(a - (uint64_t)(uintptr_t)w.dli_saddr));
    say(")\n");
  } else
    say("[rs-rearmed]   %s 0x%llx (in no library)\n", what, (unsigned long long)a);
}

// The game's function that called an import, or 0. The translation pushes no return address for the call
// (xlat/calls.py: the thunk finds the stack arguments at the guest rsp), so the guest stack doesn't say; the native
// one does: the first translated function (F_<address>, as the program exports it) among the link register (the
// thunk's, I_<slot>) and the frame records from x29 (the thunk's, then its caller's). For the game's tail jump to an
// import, the function the import returns to, as on x86-64. Each return address is looked up at its call, 4 bytes
// before it, so a call that ends a function is not taken for the next one
static uint64_t guest_caller(const ucontext_t *uc) {
  uint64_t a = uc->uc_mcontext.regs[30], fp = uc->uc_mcontext.regs[29], next;
  for (int n = 0; n < 16 && a; n++) {
    Dl_info w;
    char *end;
    if (dladdr((void *)(uintptr_t)(a - 4), &w) && w.dli_sname && w.dli_sname[0] == 'F' && w.dli_sname[1] == '_') {
      uint64_t f = strtoull(w.dli_sname + 2, &end, 16);
      if (end != w.dli_sname + 2 && !*end) return f;
    }
    if (fp & 7 || !peek(fp, &next) || !peek(fp + 8, &a) || next <= fp) break;
    fp = next;
  }
  return 0;
}

// The first vector register in the context's FPSIMD record (arm64's sigcontext: records of a magic and a size)
static void zero_v0(ucontext_t *uc) {
  uint8_t *p = (uint8_t *)uc->uc_mcontext.__reserved, *end = p + sizeof uc->uc_mcontext.__reserved;
  while (p + 8 <= end) {
    uint32_t magic, size;
    memcpy(&magic, p, 4), memcpy(&size, p + 4, 4);
    if (!magic || size < 8 || p + size > end) return;
    if (magic == 0x46508001u && size >= 32) {  // FPSIMD_MAGIC: the head, fpsr and fpcr, then v0..v31
      memset(p + 16, 0, 16);
      return;
    }
    p += size;
  }
}

// Who was running and who called: the thread's name, the registers, the link register, and the chain of frame
// records from x29 ([x29] the caller's record, [x29 + 8] its return address), as Learn & Play's report has it
// (lp/lp_host.c)
static void say_who(const ucontext_t *uc) {
  const uint64_t *x = (const uint64_t *)uc->uc_mcontext.regs;
  char name[17] = "";
  prctl(PR_GET_NAME, name);
  say("[rs-rearmed]   on the thread \"%s\"\n", name);
  for (int i = 0; i < 32; i += 8) {
    say("[rs-rearmed]  ");
    for (int k = i; k < i + 8; k++) {
      if (k < 31) say(" x%d %llx", k, (unsigned long long)x[k]);
      else say(" sp %llx", (unsigned long long)uc->uc_mcontext.sp);
    }
    say("\n");
  }
  say_where("lr", x[30]);
  uint64_t fp = x[29], next, ret;
  void *pcs[18] = {(void *)(uintptr_t)uc->uc_mcontext.pc, (void *)(uintptr_t)x[30]};
  int npcs = 2;
  for (int n = 0; n < 16; n++) {
    if (fp & 7 || !peek(fp, &next) || !peek(fp + 8, &ret) || !ret) break;
    say_where(n ? "then from" : "frames: from", ret);
    pcs[npcs++] = (void *)(uintptr_t)ret;
    if (next <= fp) break;
    fp = next;
  }
  rc_mods_in_stack(pcs, npcs);
}

static void on_fault(int sig, siginfo_t *si, void *ctx) {
  ucontext_t *uc = ctx;
  uint64_t pc = uc->uc_mcontext.pc, lr = uc->uc_mcontext.regs[30], addr = (uint64_t)si->si_addr;
  char in[96] = "";
  int i = g_running;
  if (i >= 0)
    snprintf(in, sizeof in, ", in initializer %d of %d, at 0x%llx", i + 1, g_ninits,
             (unsigned long long)(g_inits[i] - rc_slide));
  // A thunk calls an import by what its slot holds: a call of an unanswered one lands at its no-access address, with
  // the link register the thunk's
  const rsl_import *im = sig == SIGSEGV || sig == SIGBUS ? rsl_import_at(addr) : NULL;
  if (im && pc == addr && g_survey) {  // noted once, then as if it had returned 0
    if (rsl_survey_note(im)) {
      uint64_t from = guest_caller(uc);
      char at[48] = "";
      if (from) snprintf(at, sizeof at, ", from the function 0x%llx", (unsigned long long)from);
      say("[survey] %s %s (%s)%s%s\n", im->library, im->symbol, im->cls, at, in);
    }
    uc->uc_mcontext.regs[0] = 0;
    zero_v0(uc);
    uc->uc_mcontext.pc = lr;
    return;
  }
  // From here the process ends; within five seconds the alarm ends it all the same, should the report wait (loader.c)
  struct sigaction end = {.sa_handler = SIG_DFL};
  sigaction(SIGALRM, &end, NULL);
  sigset_t alrm;
  sigemptyset(&alrm);
  sigaddset(&alrm, SIGALRM);
  pthread_sigmask(SIG_UNBLOCK, &alrm, NULL);
  alarm(5);
  if (im && pc == addr) {
    uint64_t from = guest_caller(uc);
    say("[rs-rearmed] the game called %s %s (%s), which has no answer yet\n", im->library, im->symbol, im->cls);
    if (from) say("[rs-rearmed]   from the function 0x%llx%s\n", (unsigned long long)from, in);
    else if (*in) say("[rs-rearmed]  %s\n", in + 1);
    say_where("through", lr);
    _exit(3);
  }
  if (im) {
    say("[rs-rearmed] the game read %s %s (%s), which has no answer yet\n", im->library, im->symbol, im->cls);
    say_where("at", pc);
    if (*in) say("[rs-rearmed]  %s\n", in + 1);
    _exit(3);
  }
  if (g_survey) rsl_report_survey(stderr);
  say("[rs-rearmed] %s: address 0x%llx, at 0x%llx%s\n", sigdescr_np(sig), (unsigned long long)addr,
      (unsigned long long)pc, in);
  say_where("in", pc);
  say_who(uc);
#ifdef __ANDROID__  // (Android's own handler is next: rs_android_on_crash)
  return;
#endif
  _exit(4);
}

// The end of a run that reached code the translation left out (rc_no_function, which has said so): as at an exit, with
// no fault, and a status of its own beside on_fault's
static void end_run(int code) {
  (void)code;
  fflush(NULL);
  _exit(5);
}

static void watch_faults(void) {
  if (pipe2(g_peek, O_CLOEXEC | O_NONBLOCK)) g_peek[0] = g_peek[1] = -1;
  static uint8_t stack[1 << 16];  // its own: a stack that ran out is reported too
  stack_t ss = {.ss_sp = stack, .ss_size = sizeof stack};
  sigaltstack(&ss, NULL);
#ifdef __ANDROID__
  rs_android_on_crash(on_fault);
  return;
#endif
  struct sigaction sa = {0};
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGSEGV, &sa, NULL);
  sigaction(SIGBUS, &sa, NULL);
  sigaction(SIGILL, &sa, NULL);
  sigaction(SIGFPE, &sa, NULL);
}

// --- the image ------------------------------------------------------------------------------------------------
// Its __TEXT and its sections of instructions, from its own header (mapped with __TEXT, at the image's start)
static void note_code(void) {
  const struct mach_header_64 *mh = (const void *)(uintptr_t)g_info.lo;
  const uint8_t *lc = (const uint8_t *)(mh + 1);
  g_ncode = 0;
  g_info.hi = g_info.lo;  // (the runtime's rc_img_hi is its Bink library's end, where there is one)
  for (uint32_t i = 0; i < mh->ncmds; i++, lc += ((const struct load_command *)lc)->cmdsize) {
    const struct segment_command_64 *sg = (const void *)lc;
    if (sg->cmd != LC_SEGMENT_64 || !sg->vmsize || !strcmp(sg->segname, SEG_PAGEZERO)) continue;
    if (sg->vmaddr + sg->vmsize + rc_slide > g_info.hi) g_info.hi = sg->vmaddr + sg->vmsize + rc_slide;
    if (!strcmp(sg->segname, "__TEXT")) g_info.text_lo = sg->vmaddr + rc_slide, g_info.text_hi = sg->vmaddr + sg->vmsize + rc_slide;
    if (!(sg->initprot & 4)) continue;  // VM_PROT_EXECUTE
    const struct section_64 *sect = (const void *)(sg + 1);
    for (uint32_t k = 0; k < sg->nsects; k++) {
      if (!(sect[k].flags & 0x80000400u) || !sect[k].size) continue;  // S_ATTR_{PURE,SOME}_INSTRUCTIONS
      uint64_t lo = sect[k].addr + rc_slide, hi = lo + sect[k].size;
      if (g_ncode && lo >= g_code[g_ncode - 1].hi && lo - g_code[g_ncode - 1].hi < 64) g_code[g_ncode - 1].hi = hi;  // (one after another: __text, __stubs, __stub_helper)
      else if (g_ncode < MAX_CODE) g_code[g_ncode].lo = lo, g_code[g_ncode++].hi = hi;
    }
  }
}

int rsl_load(const char *path, int count_calls, rsl_info *info) {
  memset(&g_info, 0, sizeof g_info);
  // (the runtime reads the file on trust: what it is is checked here first)
  struct mach_header_64 mh;
  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    perror(path);
    return -1;
  }
  ssize_t got = read(fd, &mh, sizeof mh);
  close(fd);
  if (got != (ssize_t)sizeof mh || mh.magic != MH_MAGIC_64 || mh.cputype != CPU_TYPE_X86_64)
    return fail(path, "not an x86-64 Mach-O (the decrypted image is what tools/steamless/decrypt.py writes)");
  static char bink[4096];
  const char *slash = strrchr(path, '/');
  int dir = slash ? (int)(slash - path) + 1 : 0;
  if (snprintf(bink, sizeof bink, "%.*slibBink2Macx64.dylib", dir, path) < (int)sizeof bink && !rsl_bink_native())
    rc_library_path = bink;
  rsl_imports_begin(count_calls);
  if (rc_image_load(path)) return fail(path, "cannot be loaded");
  rsl_imports_end();
  // (rc_image_bind answers every import, so a slot with no answer is not one the table lacks: a bind the runtime
  // could not make at all)
  if (rc_stats.unresolved) {
    fprintf(stderr, "[rs-rearmed] %s: unresolved %llu slots / %llu symbols\n", path,
            (unsigned long long)rc_stats.unresolved, (unsigned long long)rc_stats.unresolved_syms);
    return -1;
  }
  g_info.lo = rc_img_lo;
  note_code();
  note_bink(bink);
  rc_end_run = end_run;
  g_ninits = rc_image_inits(&g_inits);
  g_info.ninits = g_ninits;
  watch_faults();
  *info = g_info;
  return 0;
}

// The initializers on the big native stack, each called through the runtime as dyld calls it: (argc, argv, envp,
// apple, the program's variables). RC_TRACE_INITS=1 names each before it runs, as the Mac's app does.
typedef struct {
  int argc;
  char **argv, **envp;
} init_args;

static void run_initializers(void *p) {
  static char *apple[] = {NULL};
  const init_args *a = p;
  const char *tr = getenv("RC_TRACE_INITS");
  int trace = tr && *tr && *tr != '0';
  const uint64_t args[5] = {(uint64_t)a->argc, (uint64_t)(uintptr_t)a->argv, (uint64_t)(uintptr_t)a->envp,
                            (uint64_t)(uintptr_t)apple, 0};
  for (int i = 0; i < g_ninits; i++) {
    g_running = i;
    if (trace) fprintf(stderr, "[rc] init %d/%d at 0x%llx\n", i, g_ninits, (unsigned long long)(g_inits[i] - rc_slide));
    rc_call_guest(g_inits[i], args, 5, NULL, 0, NULL);
  }
  g_running = -1;
}

int rsl_run_initializers(int argc, char **argv, char **envp) {
  init_args a = {argc, argv, envp};
  rcapp_on_big_stack(run_initializers, &a);
  return g_ninits;
}

// --- what the start puts in: all of it is in the translation already --------------------------------------------
// The game functions the program's override modules stand in for (their skip lists, which the game's translation
// left those functions out by). x86-64's switches for the game's own copies of the libraries (libraries.c, patch.c) have
// nothing to put back here
int rsl_install_overrides(void) {
  static const char *const k_switch[] = {"RS_NATIVE_PNG", "RS_NATIVE_JPEG", "RS_NATIVE_LUA", "RS_NATIVE_VORBIS", "RS_NATIVE_KISSFFT"};
  for (size_t i = 0; i < sizeof k_switch / sizeof *k_switch; i++) {
    const char *off = getenv(k_switch[i]);
    if (off && !strcmp(off, "0")) printf("%s=0: this program has the native one alone (the game's own is not in its translation)\n", k_switch[i]);
  }
  return RSL_MAC_OVERRIDES;
}

// The hook points the translation wraps (gen_image.py: its rc_hook_points)
int rsl_install_hooks(void) { return rc_hook_npoints; }

// The edit groups on now, the built-in fixes' (players 3 and 4's, `four_players`): a switch the translated code reads,
// which their constructors have set, so there is nothing to write (x86-64's patch.c writes them)
int rsl_install_edits(void) {
  int n = 0;
  for (int k = 0; k < RC_EDIT_GROUPS && rc_target_edits[k].name; k++) n += rc_edit_on[k] != 0;
  return n;
}

// The mid points that have a hook. A translated point reads its hooks each time it is reached, as on the Mac: one
// added later is taken too (rc_mid.c), and none needs a breakpoint.
int rsl_install_mids(void) {
  int n = 0;
  for (int k = 0; k < RC_MID_POINTS && rc_target_mids[k].name; k++) n += rc_mid_on[k] != 0;
  return n;
}

int rsl_mid_breakpoints(void) { return 0; }

// The start's writes done: the game's code, which nothing runs, read only, each section of instructions to the whole
// pages inside it (the image is one mapping, and __DATA is not on a 16 KB page's start). The rest is as it was, read
// and write, as a mod may write the constants among the code's. How many pages are code, or -1 with a line.
int rsl_protect_code(void) {
  uint64_t page = (uint64_t)getpagesize();
  int pages = 0;
  for (int k = 0; k < g_ncode; k++) {
    uint64_t lo = (g_code[k].lo + page - 1) & ~(page - 1), hi = g_code[k].hi & ~(page - 1);
    if (hi <= lo) continue;
    if (mprotect((void *)(uintptr_t)lo, hi - lo, PROT_READ)) {
      fprintf(stderr, "[rs-rearmed] the game's code at 0x%llx to 0x%llx cannot be made read only: ", (unsigned long long)lo,
              (unsigned long long)hi);
      perror(NULL);
      return -1;
    }
    pages += (int)((hi - lo) / page);
  }
  return pages;
}
