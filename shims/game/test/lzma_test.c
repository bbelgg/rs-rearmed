// The LZMA SDK's decoder as this tree builds it (third_party/lzma-26.06, its loop in assembly) held to the same decoder
// with its loop in C, on the streams lzma_test.py makes, whole, in pieces and damaged: the same answers, the same
// bytes, and no byte read or written outside the buffers, each of which ends at a page nothing can touch.
//
//   lzma_test CASES      (lzma_test.py runs it)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

// The decoder with its loop in C, under names of its own
#define LzmaDec_InitDicAndState plain_InitDicAndState
#define LzmaDec_Init plain_Init
#define LzmaDec_DecodeToDic plain_DecodeToDic
#define LzmaDec_DecodeToBuf plain_DecodeToBuf
#define LzmaDec_FreeProbs plain_FreeProbs
#define LzmaDec_Free plain_Free
#define LzmaProps_Decode plain_Props
#define LzmaDec_AllocateProbs plain_AllocateProbs
#define LzmaDec_Allocate plain_Allocate
#define LzmaDecode plain_Decode
#define LzmaDec_DecodeReal_3 plain_DecodeReal
#include "../third_party/lzma-26.06/C/LzmaDec.c"
#undef LzmaDec_InitDicAndState
#undef LzmaDec_Init
#undef LzmaDec_DecodeToDic
#undef LzmaDec_FreeProbs
#undef LzmaDec_AllocateProbs
void LzmaDec_Init(CLzmaDec *p);
SRes LzmaDec_AllocateProbs(CLzmaDec *p, const Byte *props, unsigned n, ISzAllocPtr alloc);
void LzmaDec_FreeProbs(CLzmaDec *p, ISzAllocPtr alloc);
SRes LzmaDec_DecodeToDic(CLzmaDec *p, SizeT limit, const Byte *src, SizeT *n, ELzmaFinishMode mode, ELzmaStatus *status);
#include "../third_party/lzma-26.06/C/Lzma2Dec.h"

static void *get(ISzAllocPtr p, size_t n) { (void)p; return malloc(n); }
static void put(ISzAllocPtr p, void *a) { (void)p; free(a); }
static const ISzAlloc g_alloc = {get, put};

static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5; return rng; }

// n bytes that end where a page without access begins, and begin where one ends when n is whole pages
typedef struct { Byte *map, *p; size_t size; } fenced;
static fenced fence(size_t n) {
  size_t page = (size_t)sysconf(_SC_PAGESIZE), room = (n + page - 1) / page * page;
  fenced f = {mmap(NULL, room + 2 * page, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), NULL, room + 2 * page};
  if (f.map == MAP_FAILED || (room && mprotect(f.map + page, room, PROT_READ | PROT_WRITE))) perror("mmap"), exit(2);
  f.p = f.map + page + room - n;
  return f;
}
static void unfence(fenced f) { munmap(f.map, f.size); }

typedef struct { SRes r; ELzmaStatus status; SizeT made, used; } answer;
// One decoding to `out` (`size` bytes), the input in pieces of up to `piece`
static answer decode(int plain, uint32_t method, const Byte *props, const Byte *in, size_t n, Byte *out, size_t size, size_t piece) {
  answer a = {SZ_OK, LZMA_STATUS_NOT_SPECIFIED, 0, 0};
  CLzma2Dec d;
  CLzmaDec *s = &d.decoder;
  LzmaDec_CONSTRUCT(s)
  if (method == 0x21) a.r = Lzma2Dec_AllocateProbs(&d, props[0], &g_alloc);
  else a.r = (plain ? plain_AllocateProbs : LzmaDec_AllocateProbs)(s, props, 5, &g_alloc);
  if (a.r) return a;
  s->dic = out, s->dicBufSize = size;
  if (method == 0x21) Lzma2Dec_Init(&d);
  else (plain ? plain_Init : LzmaDec_Init)(s);
  for (;;) {
    SizeT k = n - a.used < piece ? n - a.used : piece, at = s->dicPos;
    fenced f = {0};
    const Byte *p = in + a.used;
    if (piece < 100000) f = fence(k), memcpy(f.p, p, k), p = f.p;  // (its end, not the whole's, is where to stop)
    a.r = method == 0x21 ? Lzma2Dec_DecodeToDic(&d, size, p, &k, LZMA_FINISH_END, &a.status)
                         : (plain ? plain_DecodeToDic : LzmaDec_DecodeToDic)(s, size, p, &k, LZMA_FINISH_END, &a.status);
    if (f.map) unfence(f);
    a.used += k;
    if (a.r || s->dicPos == size || (!k && s->dicPos == at)) break;
  }
  a.made = s->dicPos;
  (plain ? plain_FreeProbs : LzmaDec_FreeProbs)(s, &g_alloc);
  return a;
}

static int failures;
static void check(int ok, const char *what, uint32_t k) {
  if (!ok && failures++ < 20) fprintf(stderr, "FAILED: %s (case %u)\n", what, k);
}

int main(int argc, char **argv) {
  FILE *f = argc == 2 ? fopen(argv[1], "rb") : NULL;
  if (!f) return fprintf(stderr, "usage: lzma_test CASES (lzma_test.py)\n"), 2;
  uint32_t h[3], cases = 0, damaged = 0, refused = 0;  // {method, packed bytes, unpacked bytes}, 5 bytes of properties, both
  Byte props[5];
  uint64_t bytes = 0;
  while (fread(h, 4, 3, f) == 3 && fread(props, 1, 5, f) == 5) {
    size_t n = h[1], size = h[2];
    fenced in = fence(n), out[2] = {fence(size), fence(size)};
    Byte *want = malloc(size + 1);
    if (fread(in.p, 1, n, f) != n || fread(want, 1, size, f) != size) return fprintf(stderr, "a case is cut short\n"), 2;
    // (an LZMA2 stream is held to what it was made from alone: Lzma2Dec.c calls the one loop)
    for (int plain = 0; plain < (h[0] == 0x21 ? 1 : 2); plain++) {
      answer a = decode(plain, h[0], props, in.p, n, out[plain].p, size, 1u << 30);
      check(a.r == SZ_OK && a.made == size && a.used == n && !memcmp(out[plain].p, want, size), plain ? "a stream, in C" : "a stream", cases);
    }
    if (size < 200000) {
      size_t piece = rnd() % 4 ? 1 + rnd() % 300 : 1 + rnd() % 20000;
      answer a = decode(0, h[0], props, in.p, n, out[0].p, size, piece);
      check(a.r == SZ_OK && a.made == size && !memcmp(out[0].p, want, size), "a stream in pieces", cases);
    }
    for (int k = 0; k < 6 && n > 6 && size < 400000; k++, damaged++) {
      Byte *bad = malloc(n);
      memcpy(bad, in.p, n);
      for (int j = 0; j <= k / 2; j++) {
        Byte *at = &bad[(k & 1 ? 0 : 5) + rnd() % (n - 5)];
        *at ^= (Byte)(1u << (rnd() % 8));
      }
      size_t room = k == 5 ? rnd() % (size + 1) : size, len = k == 4 ? rnd() % n : n;  // too little room; cut off
      fenced b = fence(len), o[2] = {fence(room), fence(room)};
      memcpy(b.p, bad, len);
      answer a[2];
      for (int plain = 0; plain < 2; plain++) {
        memset(o[plain].p, 0x5a, room);
        a[plain] = decode(h[0] == 0x21 ? 0 : plain, h[0], props, b.p, len, o[plain].p, room, 1u << 30);
      }
      refused += a[0].r != SZ_OK;
      check(a[0].r == a[1].r && a[0].status == a[1].status && a[0].made == a[1].made && a[0].used == a[1].used &&
                !memcmp(o[0].p, o[1].p, a[0].made), "a damaged stream", cases);
      unfence(b), unfence(o[0]), unfence(o[1]);
      free(bad);
    }
    cases++, bytes += size;
    unfence(in), unfence(out[0]), unfence(out[1]);
    free(want);
  }
  if (!cases) return fprintf(stderr, "no case in %s\n", argv[1]), 2;
  if (failures) printf("LZMA test: %d checks failed\n", failures);
  else
    printf("LZMA test: passed: %u streams, %.1f MB, and %u damaged (%u refused)\n", cases, (double)bytes / 1e6, damaged, refused);
  return failures != 0;
}
