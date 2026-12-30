// The image mapped at its own address, bound, and its initializers run; and beside it, with RS_NATIVE_BINK=0, the
// game's own Bink library, RAD's, mapped where there is room and bound in the same way. See rsl.h. The form is that of
// shims/game/harness/rsimage.c, which does the same in an Intel process on a Mac.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>

#include "macho.h"
#include "rc_hook.h"
#include "rsl.h"

size_t rs_huge_page(void);  // linux/compat/compat.c (rs_linux.h)

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

#define MAX_SEGS 16
#define MAX_LIBS 64
#define MAX_EXPORTS 512

// A Mach-O as the loader reads it: the game's image, or RAD's Bink library. Its addresses are where it is: the
// file's own for the image, which has nothing to rebase, and the file's moved by the slide for the library, which
// the file puts at 0.
typedef struct {
  const char *path;
  int who;  // RSL_BY_GAME or RSL_BY_BINK: whose imports its binds are
  const uint8_t *file;
  size_t size;
  const struct segment_command_64 *seg[MAX_SEGS];
  uint64_t segs[MAX_SEGS];  // each segment's address, in the file's order, as the rebase and bind tables count them
  int nsegs;
  uint64_t lo, hi, slide;
  uint64_t text_lo, text_hi, lazy_lo, lazy_hi, inits, eh, eh_size;  // __la_symbol_ptr: what its calls go through
  int ninits;
  const struct dyld_info_command *dyld;
  const struct symtab_command *symtab;
  const char *libs[MAX_LIBS];  // by ordinal - 1
  int nlibs;
} macho;

static rsl_info g_info;
static uint64_t *g_inits;  // __mod_init_func, in the image's memory
static int g_ninits;
static volatile int g_running = -1;  // the initializer being run
static int g_survey;  // rsl_survey: an unanswered function is noted and returns 0
static struct {
  const char *name;
  uint64_t at;
} g_exports[MAX_EXPORTS];  // RAD's library's
static int g_nexports;
// For rsl_protect_image: the segments the file runs (its initprot has VM_PROT_EXECUTE), and their sections that hold
// instructions
#define MAX_CODE 32
static struct {
  uint64_t lo, hi;
  int text;  // __TEXT
} g_exec[MAX_SEGS];
static struct {
  uint64_t lo, hi;
} g_code[MAX_CODE];
static int g_nexec, g_ncode, g_code_all;

static int fail(const char *path, const char *why) {
  fprintf(stderr, "[rs-rearmed] %s: %s\n", path, why);
  return -1;
}

static uint64_t uleb(const uint8_t **p) {
  uint64_t r = 0;
  int shift = 0;
  uint8_t b;
  do {
    b = *(*p)++;
    r |= (uint64_t)(b & 0x7f) << shift;
    shift += 7;
  } while (b & 0x80);
  return r;
}

static int64_t sleb(const uint8_t **p) {
  int64_t r = 0;
  int shift = 0;
  uint8_t b;
  do {
    b = *(*p)++;
    r |= (int64_t)(b & 0x7f) << shift;
    shift += 7;
  } while (b & 0x80);
  if (shift < 64 && (b & 0x40)) r |= -((int64_t)1 << shift);
  return r;
}

static int bind_one(const macho *m, uint64_t addr, int ordinal, const char *name, int64_t addend) {
  if (!name || addr < m->lo || addr + 8 > m->hi) {
    fprintf(stderr, "[rs-rearmed] %s: a bind of %s at 0x%llx, outside it\n", m->path, name ? name : "no symbol",
            (unsigned long long)addr);
    return -1;
  }
  const char *library = ordinal >= 1 && ordinal <= m->nlibs ? m->libs[ordinal - 1] : "?";
  // A call's pointer by where it is, not by which table binds it: the operators new and delete, which another
  // image may replace, have theirs bound ahead of time by the ordinary table.
  int lazy = addr >= m->lazy_lo && addr < m->lazy_hi;
  const rsl_import *im = rsl_answer(m->who, library, name, lazy);
  *(uint64_t *)addr = (lazy && im->stub ? im->stub : im->at) + (uint64_t)addend;
  return 0;
}

// dyld's bind opcodes, of the ordinary table or the lazy one.
static int run_binds(const macho *m, uint32_t off, uint32_t size, int lazy) {
  const uint8_t *p = m->file + off, *end = p + size;
  const char *name = NULL;
  uint64_t addr = 0;
  int64_t addend = 0;
  int ordinal = 0;
  while (p < end) {
    uint8_t op = *p & BIND_OPCODE_MASK, imm = *p & BIND_IMMEDIATE_MASK;
    p++;
    switch (op) {
      case BIND_OPCODE_DONE:
        if (!lazy) return 0;
        break;  // lazy binds are records that each end in DONE
      case BIND_OPCODE_SET_DYLIB_ORDINAL_IMM:
        ordinal = imm;
        break;
      case BIND_OPCODE_SET_DYLIB_ORDINAL_ULEB:
        ordinal = (int)uleb(&p);
        break;
      case BIND_OPCODE_SET_DYLIB_SPECIAL_IMM:
        ordinal = imm ? (int8_t)(0xf0 | imm) : 0;  // this image, or a flat lookup: not an import
        break;
      case BIND_OPCODE_SET_SYMBOL_TRAILING_FLAGS_IMM:
        name = (const char *)p;
        p += strlen(name) + 1;
        break;
      case BIND_OPCODE_SET_TYPE_IMM:
        break;
      case BIND_OPCODE_SET_ADDEND_SLEB:
        addend = sleb(&p);
        break;
      case BIND_OPCODE_SET_SEGMENT_AND_OFFSET_ULEB:
        addr = (imm < m->nsegs ? m->segs[imm] : 0) + uleb(&p);
        break;
      case BIND_OPCODE_ADD_ADDR_ULEB:
        addr += uleb(&p);
        break;
      case BIND_OPCODE_DO_BIND:
        if (bind_one(m, addr, ordinal, name, addend)) return -1;
        addr += 8;
        break;
      case BIND_OPCODE_DO_BIND_ADD_ADDR_ULEB:
        if (bind_one(m, addr, ordinal, name, addend)) return -1;
        addr += 8 + uleb(&p);
        break;
      case BIND_OPCODE_DO_BIND_ADD_ADDR_IMM_SCALED:
        if (bind_one(m, addr, ordinal, name, addend)) return -1;
        addr += 8 + (uint64_t)imm * 8;
        break;
      case BIND_OPCODE_DO_BIND_ULEB_TIMES_SKIPPING_ULEB: {
        uint64_t count = uleb(&p), skip = uleb(&p);
        for (uint64_t i = 0; i < count; i++, addr += 8 + skip)
          if (bind_one(m, addr, ordinal, name, addend)) return -1;
        break;
      }
      default:
        fprintf(stderr, "[rs-rearmed] an unknown bind opcode, 0x%x\n", op);
        return -1;
    }
  }
  return 0;
}

// dyld's rebase opcodes: every pointer the file holds to an address of its own moves by the slide.
static int run_rebases(const macho *m) {
  const uint8_t *p = m->file + m->dyld->rebase_off, *end = p + m->dyld->rebase_size;
  uint64_t addr = 0;
  while (p < end) {
    uint8_t op = *p & REBASE_OPCODE_MASK, imm = *p & REBASE_IMMEDIATE_MASK;
    p++;
    uint64_t count = 0, skip = 0;
    switch (op) {
      case REBASE_OPCODE_DONE:
        return 0;
      case REBASE_OPCODE_SET_TYPE_IMM:
        if (imm != REBASE_TYPE_POINTER) return fail(m->path, "a rebase of something other than a pointer");
        break;
      case REBASE_OPCODE_SET_SEGMENT_AND_OFFSET_ULEB:
        addr = (imm < m->nsegs ? m->segs[imm] : 0) + uleb(&p);
        break;
      case REBASE_OPCODE_ADD_ADDR_ULEB:
        addr += uleb(&p);
        break;
      case REBASE_OPCODE_ADD_ADDR_IMM_SCALED:
        addr += (uint64_t)imm * 8;
        break;
      case REBASE_OPCODE_DO_REBASE_IMM_TIMES:
        count = imm;
        break;
      case REBASE_OPCODE_DO_REBASE_ULEB_TIMES:
        count = uleb(&p);
        break;
      case REBASE_OPCODE_DO_REBASE_ADD_ADDR_ULEB:
        count = 1, skip = uleb(&p);
        break;
      case REBASE_OPCODE_DO_REBASE_ULEB_TIMES_SKIPPING_ULEB:
        count = uleb(&p), skip = uleb(&p);
        break;
      default:
        fprintf(stderr, "[rs-rearmed] %s: an unknown rebase opcode, 0x%x\n", m->path, op);
        return -1;
    }
    for (; count; count--, addr += 8 + skip) {
      if (addr < m->lo || addr + 8 > m->hi) return fail(m->path, "a rebase outside it");
      *(uint64_t *)addr += m->slide;
    }
  }
  return 0;
}

// C++ exceptions thrown and caught inside the image. The host's unwinder knows the ELF objects the dynamic linker
// loaded; the image's own DWARF tables (__TEXT,__eh_frame) are registered with it by hand. It is the unwinder
// libstdc++ throws through that must be told, so libgcc's function is looked up, not linked.
static int register_unwind(uint64_t eh, uint64_t eh_size) {
  void (*reg)(void *) = (void (*)(void *))dlsym(RTLD_DEFAULT, "__register_frame");
  if (!reg || !eh || eh_size < 8) return 0;
  // The unwinder reads entries until one of length zero. The section is the last of __TEXT, and the zeros that
  // fill its page end it; with none, there is nothing to register in place.
  if (eh + eh_size + 4 > g_info.text_hi || *(const uint32_t *)(eh + eh_size) != 0) return 0;
  reg((void *)eh);
  return 1;
}

int rsl_initializers_with_unwind(void) {
  const void *(*find)(void *, void *) = (const void *(*)(void *, void *))dlsym(RTLD_DEFAULT, "_Unwind_Find_FDE");
  if (!find) return 0;
  int n = 0;
  for (int i = 0; i < g_ninits; i++) {
    void *bases[3];
    n += find((void *)g_inits[i], bases) != NULL;
  }
  return n;
}

// A fault ends the run and says what it was. An unanswered import is an address in a region with no access
// (imports.c), so a call or a read of it lands here and is named.
void rsl_survey(int on) { g_survey = on; }

// What the report says, made on the stack and written at once. dprintf would do, but an older glibc's (2.35's, of
// Ubuntu 22.04) takes its buffer from malloc, whose lock the thread that faulted may hold: a fault in malloc, on a
// heap written over, would wait for itself there. 4 KiB, as a C++ name dladdr gives may run to hundreds of bytes.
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

// Eight bytes of the process's memory, or 0 where they can't be read: a read through the kernel, which a bad
// address fails instead of faulting again in the handler.
static int peek(uint64_t at, uint64_t *v) {
  struct iovec mine = {v, 8}, theirs = {(void *)(uintptr_t)at, 8};
  return process_vm_readv(getpid(), &mine, 1, &theirs, 1, 0) == 8;
}

// Where an address is: the game's code, its Bink library, a library of the process (and the nearest name it
// exports), or none.
static void say_where(const char *what, uint64_t a) {
  Dl_info w;
  if (a >= g_info.lo && a < g_info.hi)
    say("[rs-rearmed]   %s 0x%llx (the game's code)\n", what, (unsigned long long)a);
  else if (a >= g_info.bink_lo && a < g_info.bink_hi)
    say("[rs-rearmed]   %s 0x%llx (libBink2Macx64.dylib at +0x%llx)\n", what, (unsigned long long)a,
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

// Whether the code just before A is a call: E8 and four bytes, or FF with a ModRM whose reg field is 2 (through a
// register or memory, two to seven bytes with a prefix, a SIB byte or a displacement). Read through the kernel, as
// A may be any number on the stack.
static int after_call(uint64_t a) {
  uint64_t w;
  if (a < 8 || !peek(a - 8, &w)) return 0;
  const uint8_t *b = (const uint8_t *)&w;  // b[8 - k] is the byte k before A
  if (b[3] == 0xe8) return 1;
  for (int k = 2; k <= 7; k++)
    if (b[8 - k] == 0xff && (b[9 - k] >> 3 & 7) == 2) return 1;
  return 0;
}

// The stack where it stopped: the words around the stack pointer, as they are (below it, what the last calls left
// there; above it, the stopped function's and its callers'), then each word above it, as far as 16 KB, that is a
// return address: an address in the game's code, its Bink library or a library of the process, just after a call.
// Where the frame pointers are lost (a stack written over, or a library that uses rbp for something else) the
// callers are among these, with the odd stale one of a call made and returned from before.
static void say_stack(uint64_t sp) {
  for (int row = -4; row < 12; row++) {
    uint64_t at = sp + (uint64_t)(row * 32), w[4] = {0};
    int got = 0;
    for (int i = 0; i < 4; i++) got += peek(at + (uint64_t)i * 8, &w[i]);
    if (!got) continue;
    say("[rs-rearmed]   stack %s0x%x: %llx %llx %llx %llx\n", row < 0 ? "-" : "+",
        (unsigned)(row < 0 ? -row * 32 : row * 32), (unsigned long long)w[0], (unsigned long long)w[1],
        (unsigned long long)w[2], (unsigned long long)w[3]);
  }
  int found = 0;
  Dl_info d;
  for (uint64_t at = sp, w; at < sp + 16384 && found < 24 && peek(at, &w); at += 8) {
    if (!after_call(w)) continue;
    if (!(w >= g_info.text_lo && w < g_info.text_hi) && !(w >= g_info.bink_lo && w < g_info.bink_hi) &&
        !(dladdr((void *)(uintptr_t)w, &d) && d.dli_fname))
      continue;
    char what[48];
    snprintf(what, sizeof what, "return address at +0x%llx:", (unsigned long long)(at - sp));
    say_where(what, w);
    found++;
  }
}

// Who was running and who called: the thread's name, the registers, the return address a call to a bad address
// leaves on the stack (a jump there leaves none: then it is the caller's caller's), and the return addresses up the
// chain of frame pointers. The game's code keeps one in every function, as Apple's compiler does; a library built
// without them is passed over where it leaves rbp alone, and ends the chain where it uses rbp for something else.
static void say_who(const ucontext_t *uc, uint64_t pc, uint64_t addr) {
  const greg_t *r = uc->uc_mcontext.gregs;
  char name[17] = "";
  prctl(PR_GET_NAME, name);
  say("[rs-rearmed]   on the thread \"%s\"\n", name);
  say("[rs-rearmed]   rax %llx rbx %llx rcx %llx rdx %llx rsi %llx rdi %llx rbp %llx rsp %llx\n",
      (unsigned long long)r[REG_RAX], (unsigned long long)r[REG_RBX], (unsigned long long)r[REG_RCX],
      (unsigned long long)r[REG_RDX], (unsigned long long)r[REG_RSI], (unsigned long long)r[REG_RDI],
      (unsigned long long)r[REG_RBP], (unsigned long long)r[REG_RSP]);
  say("[rs-rearmed]   r8 %llx r9 %llx r10 %llx r11 %llx r12 %llx r13 %llx r14 %llx r15 %llx\n",
      (unsigned long long)r[REG_R8], (unsigned long long)r[REG_R9], (unsigned long long)r[REG_R10],
      (unsigned long long)r[REG_R11], (unsigned long long)r[REG_R12], (unsigned long long)r[REG_R13],
      (unsigned long long)r[REG_R14], (unsigned long long)r[REG_R15]);
  uint64_t sp = (uint64_t)r[REG_RSP], fp = (uint64_t)r[REG_RBP], ret, next;
  void *pcs[18] = {(void *)(uintptr_t)pc};
  int npcs = 1;
  if (pc == addr && peek(sp, &ret)) {
    say_where("called from", ret);
    pcs[npcs++] = (void *)(uintptr_t)ret;
  }
  for (int n = 0; n < 16; n++) {
    if (fp & 7 || fp < sp || fp - sp > (64u << 20) || !peek(fp, &next) || !peek(fp + 8, &ret) || !ret) break;
    say_where(n ? "then from" : "frames: from", ret);
    pcs[npcs++] = (void *)(uintptr_t)ret;
    if (next <= fp) break;
    fp = next;
  }
  rc_mods_in_stack(pcs, npcs);
  say_stack(sp);
}

static void on_fault(int sig, siginfo_t *si, void *ctx) {
  ucontext_t *uc = ctx;
  uint64_t pc = (uint64_t)uc->uc_mcontext.gregs[REG_RIP], sp = (uint64_t)uc->uc_mcontext.gregs[REG_RSP];
  uint64_t addr = (uint64_t)si->si_addr;
  char in[96] = "";
  int i = g_running;
  if (i >= 0)
    snprintf(in, sizeof in, ", in initializer %d of %d, at 0x%llx", i + 1, g_ninits, (unsigned long long)g_inits[i]);
  const rsl_import *im = sig == SIGSEGV || sig == SIGBUS ? rsl_import_at(addr) : NULL;
  if (im && pc == addr && g_survey) {  // noted once, then as if it had returned 0
    if (rsl_survey_note(im))
      say("[survey] %s %s (%s), from 0x%llx%s\n", im->library, im->symbol, im->cls,
          (unsigned long long)*(const uint64_t *)sp, in);
    uc->uc_mcontext.gregs[REG_RIP] = (greg_t) * (const uint64_t *)sp;
    uc->uc_mcontext.gregs[REG_RSP] = (greg_t)(sp + 8);
    uc->uc_mcontext.gregs[REG_RAX] = 0;
    if (uc->uc_mcontext.fpregs) memset(&uc->uc_mcontext.fpregs->_xmm[0], 0, sizeof uc->uc_mcontext.fpregs->_xmm[0]);
    return;
  }
  // From here the process ends. Saying why first may wait: standard error may be a pipe that no longer drains, and
  // dladdr waits for the loader's lock while another thread holds it, which a thread waiting on this one may. Within
  // five seconds the alarm ends the process all the same (by SIGALRM, in place of the exit status).
  struct sigaction end = {.sa_handler = SIG_DFL};
  sigaction(SIGALRM, &end, NULL);
  sigset_t alrm;
  sigemptyset(&alrm);
  sigaddset(&alrm, SIGALRM);
  pthread_sigmask(SIG_UNBLOCK, &alrm, NULL);
  alarm(5);
  if (im && pc == addr) {  // sp holds the call's return address
    say("[rs-rearmed] the game called %s %s (%s), which has no answer yet\n[rs-rearmed]   from 0x%llx%s\n",
        im->library, im->symbol, im->cls, (unsigned long long)*(const uint64_t *)sp, in);
    _exit(3);
  }
  if (im) {
    say("[rs-rearmed] the game read %s %s (%s), which has no answer yet\n[rs-rearmed]   at 0x%llx%s\n",
        im->library, im->symbol, im->cls, (unsigned long long)pc, in);
    _exit(3);
  }
  if (g_survey) rsl_report_survey(stderr);
  int bink = pc >= g_info.bink_lo && pc < g_info.bink_hi;
  say("[rs-rearmed] %s: address 0x%llx, at 0x%llx (%s)%s\n", sigdescr_np(sig), (unsigned long long)addr,
      (unsigned long long)pc,
      pc >= g_info.lo && pc < g_info.hi ? "the game's code"
      : bink                            ? "the game's Bink library"
                                        : "not the game's code",
      in);
  if (bink) say("[rs-rearmed]   in libBink2Macx64.dylib at +0x%llx\n", (unsigned long long)(pc - g_info.bink_lo));
  // Outside the game: which library or mod, and where in it, and who called (the frames that keep a frame pointer)
  Dl_info where;
  if (!(pc >= g_info.lo && pc < g_info.hi) && !bink && dladdr((void *)(uintptr_t)pc, &where) && where.dli_fname) {
    const char *base = strrchr(where.dli_fname, '/');
    say("[rs-rearmed]   in %s at +0x%llx", base ? base + 1 : where.dli_fname,
        (unsigned long long)(pc - (uint64_t)(uintptr_t)where.dli_fbase));
    if (where.dli_sname)
      say(" (%s + 0x%llx)", where.dli_sname, (unsigned long long)(pc - (uint64_t)(uintptr_t)where.dli_saddr));
    say("\n");
  }
  say_who(uc, pc, addr);
  _exit(4);
}

static void watch_faults(void) {
  static uint8_t stack[1 << 16];  // its own: a stack that ran out is reported too
  stack_t ss = {.ss_sp = stack, .ss_size = sizeof stack};
  sigaltstack(&ss, NULL);
  struct sigaction sa = {0};
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGSEGV, &sa, NULL);
  sigaction(SIGBUS, &sa, NULL);
  sigaction(SIGILL, &sa, NULL);
  sigaction(SIGFPE, &sa, NULL);
}

// The file read and its load commands checked; nothing is mapped yet.
static int read_macho(macho *m) {
  int fd = open(m->path, O_RDONLY);
  if (fd < 0) {
    perror(m->path);
    return -1;
  }
  struct stat st;
  fstat(fd, &st);
  m->size = (size_t)st.st_size;
  m->file = mmap(NULL, m->size, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (m->file == MAP_FAILED) {
    m->file = NULL;
    return fail(m->path, "cannot be read");
  }
  const struct mach_header_64 *mh = (const void *)m->file;
  if (m->size < sizeof *mh || mh->magic != MH_MAGIC_64 || mh->cputype != CPU_TYPE_X86_64 ||
      mh->sizeofcmds > m->size - sizeof *mh)
    return fail(m->path, m->who == RSL_BY_GAME ? "not an x86-64 Mach-O (the decrypted image is what tools/steamless/decrypt.py writes)"
                                               : "not an x86-64 Mach-O");
  m->lo = ~0ull;
  const uint8_t *lc = m->file + sizeof *mh;
  for (uint32_t i = 0; i < mh->ncmds; i++, lc += ((const struct load_command *)lc)->cmdsize) {
    const struct load_command *c = (const void *)lc;
    if (c->cmdsize < sizeof *c || lc + c->cmdsize > m->file + sizeof *mh + mh->sizeofcmds)
      return fail(m->path, "its load commands run past their end");
    if (c->cmd == LC_DYLD_INFO || c->cmd == LC_DYLD_INFO_ONLY) m->dyld = (const void *)c;
    if (c->cmd == LC_SYMTAB) m->symtab = (const void *)c;
    if (c->cmd == LC_LOAD_DYLIB || c->cmd == LC_LOAD_WEAK_DYLIB || c->cmd == LC_REEXPORT_DYLIB ||
        c->cmd == LC_LAZY_LOAD_DYLIB || c->cmd == LC_LOAD_UPWARD_DYLIB) {
      if (m->nlibs < MAX_LIBS) m->libs[m->nlibs++] = rsl_library_name((const char *)lc + ((const struct dylib_command *)c)->name);
    }
    if (c->cmd != LC_SEGMENT_64) continue;
    const struct segment_command_64 *sg = (const void *)c;
    if (m->nsegs == MAX_SEGS) return fail(m->path, "more segments than expected");
    m->seg[m->nsegs] = sg;
    m->segs[m->nsegs++] = sg->vmaddr;
    if (sg->fileoff > m->size || sg->filesize > m->size - sg->fileoff || sg->filesize > sg->vmsize)
      return fail(m->path, "a segment runs past the file's end");
    if (!strcmp(sg->segname, "__PAGEZERO") || !sg->vmsize) continue;
    if (sg->vmaddr < m->lo) m->lo = sg->vmaddr;
    if (sg->vmaddr + sg->vmsize > m->hi) m->hi = sg->vmaddr + sg->vmsize;
    if (!strcmp(sg->segname, "__TEXT")) m->text_lo = sg->vmaddr, m->text_hi = sg->vmaddr + sg->vmsize;
    const struct section_64 *sect = (const void *)(sg + 1);
    for (uint32_t k = 0; k < sg->nsects; k++) {
      if ((sect[k].flags & SECTION_TYPE) == S_MOD_INIT_FUNC_POINTERS) m->inits = sect[k].addr, m->ninits = (int)(sect[k].size / 8);
      if ((sect[k].flags & SECTION_TYPE) == S_LAZY_SYMBOL_POINTERS) m->lazy_lo = sect[k].addr, m->lazy_hi = sect[k].addr + sect[k].size;
      if (!strcmp(sg->segname, "__TEXT") && !strncmp(sect[k].sectname, "__eh_frame", 16)) m->eh = sect[k].addr, m->eh_size = sect[k].size;
    }
  }
  const struct dyld_info_command *d = m->dyld;
  if (!d || m->hi <= m->lo) return fail(m->path, "no segments, or no dyld information");
  if (d->bind_off > m->size || d->bind_size > m->size - d->bind_off || d->lazy_bind_off > m->size ||
      d->lazy_bind_size > m->size - d->lazy_bind_off || d->rebase_off > m->size || d->rebase_size > m->size - d->rebase_off)
    return fail(m->path, "its bind tables run past the file's end");
  uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE) - 1;
  m->hi = (m->hi + page) & ~page;  // the last segment, __LINKEDIT, ends where its bytes do
  for (int i = 0; i < m->nsegs; i++)
    if (m->seg[i]->vmaddr & page) return fail(m->path, "its segments do not fit this machine's pages");
  return 0;
}

// One region for all of it, read and write while it is put together. The image at its own address, as nothing in it
// is rebased: it must be there and nowhere else. The library where there is room, and its addresses moved there.
static int map_macho(macho *m, int own_address) {
  size_t len = m->hi - m->lo;
  void *at = mmap(own_address ? (void *)m->lo : NULL, len, PROT_READ | PROT_WRITE,
                  MAP_PRIVATE | MAP_ANONYMOUS | (own_address ? MAP_FIXED_NOREPLACE : 0), -1, 0);
  if (own_address && at != (void *)m->lo) {
    if (at != MAP_FAILED) munmap(at, len);
    fprintf(stderr, "[rs-rearmed] 0x%llx to 0x%llx, where the game's image belongs, is not free in this process\n",
            (unsigned long long)m->lo, (unsigned long long)m->hi);
    return -1;
  }
  if (at == MAP_FAILED) return fail(m->path, "no room for it");
  // On huge pages where the system has them (rs_linux.h): the copy below touches every byte of it anyway, and 28 MB of
  // code and data in 4 KB pages are more than the processor's address caches hold.
  size_t huge = rs_huge_page();
  if (huge && len >= huge) madvise(at, len, MADV_HUGEPAGE);
  m->slide = (uint64_t)at - m->lo;
  for (int i = 0; i < m->nsegs; i++) m->segs[i] += m->slide;
  m->lo += m->slide, m->hi += m->slide;
  m->text_lo += m->slide, m->text_hi += m->slide;
  if (m->lazy_hi) m->lazy_lo += m->slide, m->lazy_hi += m->slide;
  if (m->inits) m->inits += m->slide;
  if (m->eh) m->eh += m->slide;
  for (int i = 0; i < m->nsegs; i++)
    if (m->seg[i]->vmsize && strcmp(m->seg[i]->segname, "__PAGEZERO"))
      memcpy((void *)m->segs[i], m->file + m->seg[i]->fileoff, m->seg[i]->filesize);
  return 0;
}

static int bind_macho(const macho *m) {
  return run_binds(m, m->dyld->bind_off, m->dyld->bind_size, 0) ||
                 run_binds(m, m->dyld->lazy_bind_off, m->dyld->lazy_bind_size, 1)
             ? -1
             : 0;
}

// RAD's Bink library, the game's libBink2Macx64.dylib, which the setup copies beside the image: mapped, rebased,
// bound as the image is (its imports have rows in the same tables: linux/bink-imports.tsv) and its segments given
// the file's protections, as nothing writes into it. Its exported functions answer the game's imports of it. 0 with
// it loaded, not there, or not wanted, as the project's library plays the videos; -1 for a file that is there and cannot
// be.
static int load_bink(const char *image) {
  static macho m;
  if (rsl_bink_native()) return 0;
  char path[4096];
  const char *slash = strrchr(image, '/');
  int dir = slash ? (int)(slash - image) + 1 : 0;
  if (snprintf(path, sizeof path, "%.*slibBink2Macx64.dylib", dir, image) >= (int)sizeof path) return 0;
  if (access(path, F_OK)) {
    printf("the game's Bink library: not beside the image (%s), so no videos" NO_VIDEOS, path);
    return 0;
  }
  m.path = strdup(path), m.who = RSL_BY_BINK;
  if (read_macho(&m)) return -1;
  if (m.ninits) return fail(m.path, "it has initializers, and RAD's Bink library has none");
  const struct symtab_command *st = m.symtab;
  if (!st || st->symoff > m.size || st->nsyms > (m.size - st->symoff) / sizeof(struct nlist_64) || st->stroff > m.size ||
      st->strsize > m.size - st->stroff)
    return fail(m.path, "no symbol table, or one past the file's end");
  if (map_macho(&m, 0) || run_rebases(&m) || bind_macho(&m)) return -1;
  const struct nlist_64 *sym = (const void *)(m.file + st->symoff);
  const char *names = (const char *)m.file + st->stroff;
  for (uint32_t i = 0; i < st->nsyms && g_nexports < MAX_EXPORTS; i++)
    if ((sym[i].n_type & N_TYPE) == N_SECT && (sym[i].n_type & N_EXT) && sym[i].n_strx < st->strsize &&
        memchr(names + sym[i].n_strx, 0, st->strsize - sym[i].n_strx)) {
      g_exports[g_nexports].name = strdup(names + sym[i].n_strx);
      g_exports[g_nexports++].at = sym[i].n_value + m.slide;
    }
  uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE) - 1;
  for (int i = 0; i < m.nsegs; i++) {
    if (!m.seg[i]->vmsize) continue;
    if (mprotect((void *)m.segs[i], (m.seg[i]->vmsize + page) & ~page, (int)(m.seg[i]->initprot & 7))) {
      perror("[rs-rearmed] the Bink library's code cannot be made executable");
      return -1;
    }
  }
  munmap((void *)m.file, m.size);
  g_info.bink_lo = m.lo, g_info.bink_hi = m.hi;
  g_info.bink_exports = g_nexports;
  return 0;
}

void *rsl_bink_symbol(const char *name) {
  for (int i = 0; i < g_nexports; i++)
    if (!strcmp(g_exports[i].name, name)) return (void *)(uintptr_t)g_exports[i].at;
  return NULL;
}

// For rsl_protect_image, the image's alone (RAD's library is mapped as its file asks, its code never written): the
// segments it runs, and their sections that hold instructions.
static void note_code(const macho *m) {
  g_nexec = g_ncode = g_code_all = 0;
  for (int i = 0; i < m->nsegs; i++) {
    const struct segment_command_64 *sg = m->seg[i];
    if (!sg->vmsize || !strcmp(sg->segname, "__PAGEZERO") || !(sg->initprot & 4)) continue;  // VM_PROT_EXECUTE
    g_exec[g_nexec++] = (typeof(g_exec[0])){m->segs[i], m->segs[i] + sg->vmsize, !strcmp(sg->segname, "__TEXT")};
    const struct section_64 *sect = (const void *)(sg + 1);
    for (uint32_t k = 0; k < sg->nsects; k++)
      if ((sect[k].flags & 0x80000400u) && sect[k].size) {  // S_ATTR_{PURE,SOME}_INSTRUCTIONS
        if (g_ncode < MAX_CODE) g_code[g_ncode++] = (typeof(g_code[0])){sect[k].addr + m->slide, sect[k].addr + m->slide + sect[k].size};
        else g_code_all = 1;  // more than this has room for: every page of it taken as code
      }
  }
}

int rsl_load(const char *path, int count_calls, rsl_info *info) {
  static macho m;
  memset(&g_info, 0, sizeof g_info);
  memset(&m, 0, sizeof m);
  m.path = path, m.who = RSL_BY_GAME;
  if (read_macho(&m) || map_macho(&m, 1)) return -1;
  g_info.lo = m.lo, g_info.hi = m.hi;
  g_info.text_lo = m.text_lo, g_info.text_hi = m.text_hi;
  g_ninits = m.ninits;
  note_code(&m);

  rsl_imports_begin(count_calls);
  // The library first: its exports are what the image's imports of it are bound to.
  if (load_bink(path) || bind_macho(&m)) return -1;
  rsl_imports_end();
  // Weak binds are left: a definition the image shares with itself already points into the image, and the
  // operators new and delete have ordinary binds as well.

  // Each segment as the file asks (Mach-O's protection bits are mmap's), and writable as well, for the start: the
  // program writes its jumps into the code, and the mods their edits; and where the game's code is translated the
  // image is data, all of it writable, so a mod may change constants among the code's (__TEXT's __const). Once the
  // start's writes are done, rsl_protect_image makes the code read and run only.
  uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE) - 1;
  for (int i = 0; i < m.nsegs; i++) {
    if (!m.seg[i]->vmsize || !strcmp(m.seg[i]->segname, "__PAGEZERO")) continue;
    if (mprotect((void *)m.segs[i], (m.seg[i]->vmsize + page) & ~page, (int)(m.seg[i]->initprot & 7) | PROT_WRITE)) {
      perror("[rs-rearmed] the image's code cannot be made executable");
      return -1;
    }
  }
  uint64_t lo = m.lo, hi = m.hi, inits = m.inits;
  if (g_ninits && (inits < lo || inits + (uint64_t)g_ninits * 8 > hi)) return fail(path, "its initializers lie outside it");
  g_inits = (uint64_t *)inits;
  for (int i = 0; i < g_ninits; i++)
    if (g_inits[i] < lo || g_inits[i] >= hi) return fail(path, "an initializer lies outside it");
  g_info.ninits = g_ninits;
  g_info.unwind = register_unwind(m.eh, m.eh_size);
  watch_faults();
  munmap((void *)m.file, m.size);
  *info = g_info;
  return 0;
}

uint64_t rsl_image_end(void) { return g_info.hi; }

// The game's code read and run, and not written, once the start's writes are done (main.c calls it through
// rsl_protect_code, after the mid points): the pages that hold a section of instructions (__TEXT's __text, __stubs,
// __stub_helper; all of a __TEXT with no sections, a made-up image's) become read-execute, and every other page of a
// segment the file runs read-write, no longer executable. That is the constants and strings among the code's, which a
// mod may write as it may where the image is data (rearmed-mods' Non-Stop Play timer does, as the game runs), the
// Mach-O header and the unwind tables, and __LINKEDIT, which the decrypted file maps executable. So no page of the
// image is both written and run; __DATA is as it was. The code is made read-execute before the rest loses its X, so
// that no instruction is ever on a page that can't be run. How many pages are code, or -1 with a line.
static int is_code(uint64_t lo, uint64_t hi) {
  if (g_code_all) return 1;
  for (int k = 0; k < g_ncode; k++)
    if (g_code[k].lo < hi && g_code[k].hi > lo) return 1;
  return 0;
}

int rsl_protect_image(void) {
  uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE);
  int code_pages = 0;
  for (int pass = 0; pass < 2; pass++)  // the code, then the rest
    for (int i = 0; i < g_nexec; i++) {
      uint64_t lo = g_exec[i].lo, hi = (g_exec[i].hi + page - 1) & ~(page - 1);
      int all = g_exec[i].text && !is_code(lo, hi);
      for (uint64_t at = lo, end; at < hi; at = end) {
        int code = all || is_code(at, at + page);
        for (end = at + page; end < hi && (all || is_code(end, end + page)) == code;) end += page;
        if (code != !pass) continue;
        if (mprotect((void *)at, end - at, code ? PROT_READ | PROT_EXEC : PROT_READ | PROT_WRITE)) {
          fprintf(stderr, "[rs-rearmed] the game's image at 0x%llx to 0x%llx cannot be made %s: ", (unsigned long long)at,
                  (unsigned long long)end, code ? "read and run only" : "not executable");
          perror(NULL);
          return -1;
        }
        if (code) code_pages += (int)((end - at) / page);
      }
    }
  return code_pages;
}

int rsl_run_initializers(int argc, char **argv, char **envp) {
  static char *apple[] = {NULL};
  for (int i = 0; i < g_ninits; i++) {
    g_running = i;
    ((void (*)(int, char **, char **, char **, void *))(uintptr_t)g_inits[i])(argc, argv, envp, apple, NULL);
  }
  g_running = -1;
  return g_ninits;
}
