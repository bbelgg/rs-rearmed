// The 7-Zip archives both games unpack at every start (the cacheN.7z inside cache.psarc and the overlay's), by the LZMA
// SDK of today (shims/game/third_party/lzma-26.06, its loop in assembly on x86-64 and arm64) and zlib-ng's CRC-32, in the
// place of the SDK of 2010 both were built with. One source for both games, by the two functions all of it goes
// through, as pre hooks: the game's own 7-Zip code reads the archive's lists and its stream, and runs whenever a hook
// lets it.
//
//   sz_folder_decode  (folder, sizes of its packed streams, ILookInStream *, uint64_t start, out, out's size, ISzAlloc *)
//                     -> SRes: SzFolder_Decode, one folder's data unpacked. The hook has the folders of one coder, LZMA
//                     or LZMA2, which are all there are in the games' archives and the overlay's. Any other folder
//                     (stored, a filter before it, BCJ2, damaged lists) is the game's own to do, or to refuse.
//   sz_crc_update     (uint32_t crc, data, size, table) -> crc: the CRC-32 of what was unpacked, and of the archive's
//                     lists.
//
// RS_NATIVE_7Z: 0, the game's own code; check, both, with the differences in the log; else, and by default, the native
// one. Linux builds this, for both games; the Mac's and iOS's apps don't have it yet (docs/mac/details/PLAN.md).
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "Lzma2Dec.h"
#include "rc_mod.h"

enum { OWN, NATIVE, BOTH };
static int mode_ = -1;
static int mode(void) {
  if (__builtin_expect(mode_ < 0, 0)) {
    const char *e = getenv("RS_NATIVE_7Z");
    int m = !e || !*e ? NATIVE : !strcmp(e, "0") ? OWN : !strcmp(e, "check") ? BOTH : NATIVE;
    if (e && *e && mode_ < 0)
      fprintf(stderr, "[rs-mods] the 7-Zip archives: %s (RS_NATIVE_7Z=%s)\n",
              m == BOTH ? "native and the game's own, compared" : m ? "native" : "the game's own code", e);
    mode_ = m;
  }
  return mode_;
}
// (what a native function reads and writes, in its place between the game's own loads and stores, which on arm64 have
// fences to keep x86's order)
#define FENCE() __atomic_thread_fence(__ATOMIC_ACQ_REL)

static uint64_t n_checked, n_bad;
static void checked(const char *what, int same) {
  uint64_t n = __atomic_add_fetch(&n_checked, 1, __ATOMIC_RELAXED);
  if (!same && __atomic_fetch_add(&n_bad, 1, __ATOMIC_RELAXED) < 20) fprintf(stderr, "[rs-mods] 7-Zip: %s: a difference\n", what);
  if (n >= 64 && !(n & (n - 1)))
    fprintf(stderr, "[rs-mods] 7-Zip: %llu calls compared, %llu different\n", (unsigned long long)n, (unsigned long long)n_bad);
}

// For the tests (linux/test/crypto_test.c, win-x86/test/natives_compare.c): the mode from here on, and how many calls
// were compared and how many of them differed
void rs_sevenzip_test(int mode, uint64_t counts[2]);
void rs_sevenzip_test(int mode, uint64_t counts[2]) {
  mode_ = mode;
  counts[0] = n_checked, counts[1] = n_bad;
}

// --- the SDK's structures as both games have them (LZMA SDK 9.20: Types.h, 7zIn.h), with pointers of the game's width
#define WORD ((size_t)rc_guest_ptr_size)
static void *ptr_at(const uint8_t *p, int k) { return rc_mod_ptr(p + (size_t)k * WORD); }
static size_t size_at(const uint8_t *p) { return WORD == 8 ? (size_t)RC_LD(uint64_t, p) : RC_LD(uint32_t, p); }

// The one coder of a folder without another: {coders, bind pairs, packed streams, unpacked sizes; the number of
// coders, of bind pairs, of packed streams}, as SzFolder_Decode's own check of it has it
static const uint8_t *one_coder(const uint8_t *folder) {
  const uint8_t *n = folder + 4 * WORD, *coder = ptr_at(folder, 0), *packed = ptr_at(folder, 2);
  if (RC_LD(uint32_t, n) != 1 || RC_LD(uint32_t, n + 4) != 0 || RC_LD(uint32_t, n + 8) != 1 || !coder || !packed ||
      RC_LD(uint32_t, packed) != 0)
    return NULL;
  return RC_LD(uint32_t, coder) == 1 && RC_LD(uint32_t, coder + 4) == 1 ? coder : NULL;  // {in and out streams, method, props}
}

// The archive's stream, {Look, Skip, Read, Seek}, called as the game calls it, with what it writes its answers to in
// memory the game can be given: a few blocks, as two archives may be read at once
typedef struct answer {
  uint64_t value[2];
  struct answer *next;
} answer;
static answer *g_free;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static answer *answer_take(void) {
  pthread_mutex_lock(&g_mu);
  answer *a = g_free;
  if (a) g_free = a->next;
  pthread_mutex_unlock(&g_mu);
  return a ? a : rc_guest_alloc(sizeof *a);
}
static void answer_give(answer *a) {
  pthread_mutex_lock(&g_mu);
  a->next = g_free;
  g_free = a;
  pthread_mutex_unlock(&g_mu);
}
#define U64(p) ((uint64_t)(uintptr_t)(p))
static SRes stream_call(const uint8_t *stream, int slot, uint64_t a, uint64_t b, int n) {
  return (SRes)(int32_t)rc_call_guest(U64(ptr_at(stream, slot)), (const uint64_t[]){U64(stream), a, b}, n, 0, 0, 0);
}
static SRes seek_to(const uint8_t *stream, answer *a, uint64_t at) {
  a->value[0] = at;
  return stream_call(stream, 3, U64(&a->value[0]), 0, 3);  // SZ_SEEK_SET
}
static SRes look(const uint8_t *stream, answer *a, const Byte **p, size_t *n) {
  a->value[0] = 0, a->value[1] = *n;
  SRes r = stream_call(stream, 0, U64(&a->value[0]), U64(&a->value[1]), 3);
  *p = rc_mod_ptr(&a->value[0]);
  *n = size_at((const uint8_t *)&a->value[1]);
  return r;
}
static SRes skip(const uint8_t *stream, size_t n) { return stream_call(stream, 1, n, 0, 2); }

static void *host_alloc(ISzAllocPtr p, size_t n) { (void)p; return malloc(n); }
static void host_free(ISzAllocPtr p, void *a) { (void)p; free(a); }
static const ISzAlloc g_alloc = {host_alloc, host_free};

// SzDecodeLzma and SzDecodeLzma2 of the SDK the games have, their answers in their order, over today's decoder
#define LZMA 0x30101
#define LZMA2 0x21
static SRes decode(uint64_t method, const Byte *props, size_t nprops, uint64_t in_size, const uint8_t *stream, answer *a,
                   Byte *out, size_t size) {
  CLzma2Dec d;
  CLzmaDec *s = &d.decoder;
  Lzma2Dec_CONSTRUCT(&d)
  if (method == LZMA2 && nprops != 1) return SZ_ERROR_DATA;
  SRes r = method == LZMA2 ? Lzma2Dec_AllocateProbs(&d, props[0], &g_alloc) : LzmaDec_AllocateProbs(s, props, (unsigned)nprops, &g_alloc);
  if (r != SZ_OK) return r;
  s->dic = out, s->dicBufSize = size;
  if (method == LZMA2) Lzma2Dec_Init(&d);
  else LzmaDec_Init(s);
  for (;;) {
    const Byte *in = NULL;
    size_t ahead = in_size < 1 << 18 ? (size_t)in_size : 1 << 18;
    if ((r = look(stream, a, &in, &ahead)) != SZ_OK) break;
    SizeT used = ahead, at = s->dicPos;
    ELzmaStatus status;
    r = method == LZMA2 ? Lzma2Dec_DecodeToDic(&d, size, in, &used, LZMA_FINISH_END, &status)
                        : LzmaDec_DecodeToDic(s, size, in, &used, LZMA_FINISH_END, &status);
    in_size -= used;
    if (r != SZ_OK) break;
    if (s->dicPos == size || (used == 0 && at == s->dicPos)) {
      if (s->dicPos != size || used != ahead ||
          (status != LZMA_STATUS_FINISHED_WITH_MARK && (method == LZMA2 || status != LZMA_STATUS_MAYBE_FINISHED_WITHOUT_MARK)))
        r = SZ_ERROR_DATA;
      break;
    }
    if ((r = skip(stream, used)) != SZ_OK) break;
  }
  Lzma2Dec_FreeProbs(&d, &g_alloc);
  return r;
}

static _Thread_local struct {  // a check's: what the native one made, for the game's to be held to
  Byte *mine, *out;
  size_t size;
  SRes r;
} t_check;

static int before_folder_decode(rc_ctx *c, void *user) {
  (void)user;
  t_check.mine = NULL;
  int m = mode();
  if (m == OWN) return 0;
  OV_ARGS(a, c);
  const uint8_t *folder = OV_PTR(a, const uint8_t), *packs = OV_PTR(a, const uint8_t), *stream = OV_PTR(a, const uint8_t);
  uint64_t start = OV_U64(a);
  Byte *out = OV_PTR(a, Byte);
  size_t size = (size_t)OV_U64(a);
  const uint8_t *coder = one_coder(folder);
  uint64_t method = coder ? RC_LD(uint64_t, coder + 8) : 0;
  if (method != LZMA && method != LZMA2) return 0;
  Byte *to = m == BOTH ? malloc(size + 1) : out;
  answer *ans = answer_take();
  if (!ans || (m == BOTH && !to)) {
    if (ans) answer_give(ans);
    if (m == BOTH) free(to);
    return 0;
  }
  FENCE();
  SRes r = seek_to(stream, ans, start);
  if (r == SZ_OK) r = decode(method, ptr_at(coder + 16, 0), size_at(coder + 16 + WORD), RC_LD(uint64_t, packs), stream, ans, to, size);
  FENCE();
  answer_give(ans);
  if (m == BOTH) {  // (the game's own starts with its own seek)
    t_check.mine = to, t_check.out = out, t_check.size = size, t_check.r = r;
    return 0;
  }
  OV_RET_I32(c, r);
  return 1;
}

static void after_folder_decode(rc_ctx *c, void *user) {
  (void)user;
  if (!t_check.mine) return;
  SRes r = (SRes)(int32_t)c->r[0];
  checked("a folder", r == t_check.r && (r != SZ_OK || !memcmp(t_check.mine, t_check.out, t_check.size)));
  free(t_check.mine);
  t_check.mine = NULL;
}

static _Thread_local uint32_t t_crc;
static int before_crc_update(rc_ctx *c, void *user) {
  (void)user;
  int m = mode();
  if (m == OWN) return 0;
  OV_ARGS(a, c);
  uint32_t v = OV_U32(a);
  const Bytef *p = OV_PTR(a, const Bytef);
  size_t n = (size_t)OV_U64(a);
  FENCE();
  v = ~v;  // (zlib's crc32 turns the bits over at both ends, as the caller here does itself)
  for (uInt k; n; n -= k, p += k) k = n < 1u << 30 ? (uInt)n : 1u << 30, v = (uint32_t)crc32(v, p, k);
  v = ~v;
  if (m == BOTH) {
    t_crc = v;
    return 0;
  }
  OV_RET_I32(c, v);
  return 1;
}
static void after_crc_update(rc_ctx *c, void *user) {
  (void)user;
  if (mode() == BOTH) checked("a CRC-32", (uint32_t)c->r[0] == t_crc);
}

__attribute__((constructor)) static void sevenzip_init(void) {
  rc_hook_add_name("sz_folder_decode", before_folder_decode, after_folder_decode, NULL);
  rc_hook_add_name("sz_crc_update", before_crc_update, after_crc_update, NULL);
}
