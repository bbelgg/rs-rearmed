// A test's mod for x86-64: a trap at each function of a list, in the Mac game's own code, to see which of them a run
// reaches. It is the proof of a list of dead code (tools/targets/mac-x64/drops.map) that needs no build without it:
//
//   make -C linux ../build/linux/test/mods/trap_mod.so
//   RS_TRAPS=build/linux/target/skip/online_code.skip RS_TRAPS_LOG=FILE RS_MODS_PATH=.../trap_mod.so <the game's start>
//
// (the build makes the skip lists: tools/targets/targets.py gen. Several lists have commas between.)
//
// Each line of a list is `ADDRESS drop`: a function that should not be reached. One that is gets a line in the log with
// what called it (its return address, then the frames above), and then goes on as it is, so that one run tells all of
// them. `ADDRESS empty` is a start-up function: a return stands in its place, as in the build without the dead code.
// `ADDRESS true` returns 1 in place of the function, for one whose native counterpart x86-64 doesn't have.
#define _GNU_SOURCE  // (the registers' names, process_vm_readv)
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>

#include "rc_mod.h"

typedef struct {
  uint64_t at;
  uint16_t was;  // the two bytes the trap (ud2) is in place of
} trap;
static trap *g_traps;
static int g_n, g_out = 2;
static struct sigaction g_before;

static int find(uint64_t at) {
  int lo = 0, hi = g_n - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (g_traps[mid].at == at) return mid;
    if (g_traps[mid].at < at) lo = mid + 1;
    else hi = mid - 1;
  }
  return -1;
}

static int peek(uint64_t at, uint64_t *v) {
  struct iovec here = {v, 8}, there = {(void *)at, 8};
  return process_vm_readv(getpid(), &here, 1, &there, 1, 0) == 8;
}

static int writable(uint64_t at, int on) {
  return mprotect((void *)(at & ~4095ull), 8192, PROT_READ | PROT_EXEC | (on ? PROT_WRITE : 0));
}

static void on_trap(int sig, siginfo_t *si, void *ctx) {
  greg_t *g = ((ucontext_t *)ctx)->uc_mcontext.gregs;
  uint64_t at = (uint64_t)g[REG_RIP], ret = 0, fp = (uint64_t)g[REG_RBP], next;
  int k = find(at);
  if (k < 0) {  // not one of these: the program's own report of a fault
    if (g_before.sa_flags & SA_SIGINFO && g_before.sa_sigaction) g_before.sa_sigaction(sig, si, ctx);
    else signal(SIGILL, SIG_DFL);
    return;
  }
  char line[700];
  int n = snprintf(line, sizeof line, "reached 0x%llx from", (unsigned long long)at);
  if (peek((uint64_t)g[REG_RSP], &ret)) n += snprintf(line + n, sizeof line - (size_t)n, " 0x%llx", (unsigned long long)ret);
  for (int i = 0; i < 14 && peek(fp, &next) && peek(fp + 8, &ret); i++) {
    n += snprintf(line + n, sizeof line - (size_t)n, " 0x%llx", (unsigned long long)ret);
    if (next <= fp) break;
    fp = next;
  }
  line[n++] = '\n';
  if (write(g_out, line, (size_t)n) < 0) {}
  writable(at, 1);
  memcpy((void *)at, &g_traps[k].was, 2);  // (once is enough, and the game goes on)
  writable(at, 0);
}

static int by_address(const void *a, const void *b) {
  uint64_t x = ((const trap *)a)->at, y = ((const trap *)b)->at;
  return x < y ? -1 : x > y;
}

// One list's lines: the traps into g_traps, the rest written into the game's code at once
static int read_list(const char *path) {
  static const uint8_t ret[] = {0xc3}, ret1[] = {0xb8, 1, 0, 0, 0, 0xc3};  // ret; mov eax, 1; ret
  FILE *f = fopen(path, "r");
  if (!f) return perror(path), 0;
  char line[128], how[16];
  int replaced = 0;
  while (fgets(line, sizeof line, f)) {
    unsigned long long at;
    if (sscanf(line, "%llx %15s", &at, how) != 2) continue;
    const uint8_t *code = !strcmp(how, "empty") ? ret : !strcmp(how, "true") ? ret1 : NULL;
    if (code) {
      writable(at, 1);
      memcpy((void *)at, code, code == ret ? sizeof ret : sizeof ret1);
      writable(at, 0);
      replaced++;
    } else if (!strcmp(how, "drop")) {
      if (g_n % 4096 == 0) g_traps = realloc(g_traps, (size_t)(g_n + 4096) * sizeof *g_traps);
      g_traps[g_n++].at = at;
    }
  }
  fclose(f);
  return replaced;
}

__attribute__((constructor)) static void init(void) {
  const char *lists = getenv("RS_TRAPS"), *log = getenv("RS_TRAPS_LOG");
  if (!lists) return;
  if (log) g_out = open(log, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  int replaced = 0;
  char *all = strdup(lists), *save = NULL;
  for (char *p = strtok_r(all, ",", &save); p; p = strtok_r(NULL, ",", &save)) replaced += read_list(p);
  free(all);
  qsort(g_traps, (size_t)g_n, sizeof *g_traps, by_address);
  struct sigaction sa = {0};
  sa.sa_sigaction = on_trap;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
  sigaction(SIGILL, &sa, &g_before);
  for (int i = 0; i < g_n; i++) {
    writable(g_traps[i].at, 1);
    memcpy(&g_traps[i].was, (void *)g_traps[i].at, 2);
    memcpy((void *)g_traps[i].at, "\x0f\x0b", 2);  // ud2
    writable(g_traps[i].at, 0);
  }
  fprintf(stderr, "[trap-mod] %d functions trapped, %d replaced by a return\n", g_n, replaced);
}
