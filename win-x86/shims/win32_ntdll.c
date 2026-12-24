// ntdll: what the C runtime DLLs import of it directly. Microsoft's take RtlUnwind alone. Wine's (win-x86/crt/wine) take
// the rest too: the time, what is known of an open file (win32_kfile.c), the bit sets that scanf reads "%[a-z]" into, and
// where their error messages go.
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "win32_shims.h"

void rc32_imp_RtlUnwind(rc_ctx *c);  // rc32_seh.c

static void n_NtQuerySystemTime(rc_ctx *c) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  w32_wr64(w32_arg(c, 0), ((uint64_t)t.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)t.tv_nsec / 100);
  w32_ret(c, 0, 1);
}
static void n_RtlTimeToSecondsSince1970(rc_ctx *c) {  // (time, seconds); 0 for a time that 32 bits have no room for
  uint64_t s;
  memcpy(&s, RC32_H(w32_arg(c, 0)), 8);
  s = s / 10000000ull - 11644473600ull;
  if (!(s >> 32)) w32_wr32(w32_arg(c, 1), (uint32_t)s);
  w32_ret(c, !(s >> 32), 2);
}

// RTL_BITMAP: the number of bits, and the address of the words that hold them, the lowest bit first
static void n_RtlInitializeBitMap(rc_ctx *c) {  // (bitmap, words, bits)
  w32_wr32(w32_arg(c, 0), w32_arg(c, 2));
  w32_wr32(w32_arg(c, 0) + 4, w32_arg(c, 1));
  w32_ret(c, 0, 3);
}
static uint8_t *bitmap(rc_ctx *c, uint32_t *first, uint32_t *n) {  // the bytes, for (bitmap, first, n); n 0 when some are not in it
  uint32_t g = w32_arg(c, 0), size = w32_rd32(g);
  *first = w32_arg(c, 1);
  *n = w32_arg(c, 2);
  if (*first > size || *n > size - *first) *n = 0;
  return RC32_H(w32_rd32(g + 4));
}
static void n_RtlSetBits(rc_ctx *c) {
  uint32_t k, n;
  uint8_t *b = bitmap(c, &k, &n);
  for (; n; n--, k++) b[k / 8] |= (uint8_t)(1u << k % 8);
  w32_ret(c, 0, 3);
}
static int all_bits(rc_ctx *c, int v) {
  uint32_t k, n;
  const uint8_t *b = bitmap(c, &k, &n);
  if (!n) return 0;
  for (; n; n--, k++)
    if ((b[k / 8] >> k % 8 & 1) != v) return 0;
  return 1;
}
static void n_RtlAreBitsSet(rc_ctx *c) { w32_ret(c, all_bits(c, 1), 3); }
static void n_RtlAreBitsClear(rc_ctx *c) { w32_ret(c, all_bits(c, 0), 3); }

// Wine's messages (cdecl): a header, then the text. Only its errors are compiled in (win-x86/crt/wine/build.sh)
static void n_dbg_header(rc_ctx *c) {  // (class, channel, function); a channel's name follows its flags, one byte
  fprintf(stderr, "wine: %s:%s: ", w32_cstr(w32_arg(c, 1)) + 1, w32_arg(c, 2) ? w32_cstr(w32_arg(c, 2)) : "");
  w32_ret(c, 1, 0);
}
static void n_dbg_output(rc_ctx *c) {
  fputs(w32_cstr(w32_arg(c, 0)), stderr);
  w32_ret(c, 1, 0);
}
static void n_dbg_strdup(rc_ctx *c) {  // a copy for as long as a message takes: the last 32
  static uint32_t copies[32], at;
  const char *s = w32_cstr(w32_arg(c, 0));
  uint32_t n = (uint32_t)strlen(s) + 1, p = w32_heap_alloc(n);
  if (p) memcpy(RC32_H(p), s, n);
  w32_heap_free(__atomic_exchange_n(&copies[__atomic_fetch_add(&at, 1, __ATOMIC_RELAXED) % 32], p, __ATOMIC_ACQ_REL));
  w32_ret(c, p, 0);
}

#define N(n) {#n, n_##n}
static const w32_export fns[] = {
    {"RtlUnwind", rc32_imp_RtlUnwind}, N(NtQuerySystemTime), N(RtlTimeToSecondsSince1970), N(RtlInitializeBitMap),
    N(RtlSetBits), N(RtlAreBitsSet), N(RtlAreBitsClear), {"__wine_dbg_header", n_dbg_header},
    {"__wine_dbg_output", n_dbg_output}, {"__wine_dbg_strdup", n_dbg_strdup},
};
extern const w32_dll w32_dll_ntdll_file;
W32_DLL(w32_dll_ntdll, "ntdll.dll", fns, &w32_dll_ntdll_file);
