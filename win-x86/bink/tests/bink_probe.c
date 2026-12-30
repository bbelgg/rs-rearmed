// Plays .bk2 files without the game, as the game plays them (its player: win-x86/shims/win32_bink.c says how), through
// the players the program has: the translated bink2w32.dll, on the game's own Win32 seam, and the native one
// (win32_bink.c, with the library beside the program). With both, it compares them: every frame's picture byte by byte,
// every sample of the sound.
//
//   bink_probe [options] <bink2w32.dll rebased to 0x12000000, or - for none> <file.bk2>...
//     -n N         the first N frames
//     -native, -dll  that player alone
//     -hash        a line for each file: its frames, a hash of their pictures, the sound's bytes and a hash of them
//                  (shims/bink/test/made_up.py compares it)
//     -png F -at K frame K as a PNG
//     -wait        at the video's pace (BinkWait)
//     -v           each frame that differs
//
// It checks the header, that the frames are pictures (not constant, changing) and that the sound is not silence, and
// says what a frame takes (decoding, and the copy). LP_LOG=1 lists each Win32 import's first call (the seam the DLL
// needs, in order).
//
// Built by build.sh beside this file, with the DLL's translation; and by linux/lp/lp.mk (check-lp-bink) without it. The
// DLL, the game's videos and everything made from them are build inputs, never committed.
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include "rc32.h"
#include "win32_shims.h"

#ifdef __APPLE__  // (on Linux the program's own objects have these)
// rc_tramp / rc_setjmp look functions up by address; for this process that is the 32-bit table
rc_fn rc_lookup(uint64_t addr) { return rc32_lookup((uint32_t)addr); }
// no main image in this process: the seam's rc32_import_call has nothing to index
const rc32_import rc32_imports[] = {{0}};
const int rc32_imports_len = 0;
#endif

extern rc32_module bink2w32_rc32_mod __attribute__((weak));

#define GAME_OPEN_FLAGS 0x03084000u  // BINKIOPROCESSOR | BINKIOSIZE | BINKNOSKIP | BINKSNDTRACK
#define GAME_COPY_FLAGS 0x80000003u  // BINKCOPYALL | BINKSURFACE32: B, G, R, 0

static rc_ctx *C;
static uint32_t bink_base;
static int verbose, hashing, waiting, max_frames = 1 << 30, png_at = 24, fails;
static const char *png;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

enum { DLL, NATIVE, PLAYERS };
static const char *const player_name[PLAYERS] = {"bink2w32.dll", "native"};
static int have[PLAYERS];

static uint32_t bink(int player, const char *name, int n, ...) {  // the exports are stdcall: _BinkOpen@8
  uint32_t a[8];
  va_list ap;
  va_start(ap, n);
  for (int k = 0; k < n; k++) a[k] = va_arg(ap, uint32_t);
  va_end(ap);
  char dec[96];
  snprintf(dec, sizeof dec, "bink2w32.dll!_%s@%d", name, 4 * n);
  if (player == DLL) {
    uint32_t f = rc32_image_export(bink_base, strchr(dec, '!') + 1);
    if (f) return w32_guest_call(C, f, W32_STDCALL, 0, a, n, 0);
  } else {
    rc_fn f = w32_import(dec);
    if (f) {  // the arguments at esp, which the shim removes, as an import's thunk calls it
      C->r[4] = (uint32_t)(C->r[4] - 4 * (uint32_t)n);
      memcpy(RC32_H(C->r[4]), a, 4 * (size_t)n);
      f(C);
      return (uint32_t)C->r[0];
    }
  }
  fprintf(stderr, "bink_probe: %s has no %s\n", player_name[player], dec);
  exit(2);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

// --- the game's reader: a BINKIO whose functions the guest has -----------------------------------------------------------
// The file is a host FILE, its number in the reader's own words (0x80 on), where the game keeps its own file object.
static FILE *files[64];
static uint64_t r_read(FILE *f, uint32_t offset, uint32_t dest, uint32_t size) {
  static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;  // (the DLL reads on a thread of its own too)
  pthread_mutex_lock(&mu);
  if (offset != ~0u) fseek(f, offset, SEEK_SET);
  uint64_t n = fread(RC32_H(dest), 1, size, f);
  pthread_mutex_unlock(&mu);
  return n;
}
#define FILE_OF(a) files[w32_rd32((a)[0] + 0x80)]
static uint64_t r_header(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, r_read(FILE_OF(a), a[1], a[2], a[3]); }
static uint64_t r_frame(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, r_read(FILE_OF(a), a[2], a[3], a[4]); }
static uint64_t r_size(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, a[1]; }
static uint64_t r_none(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, (void)a, 0; }
static uint64_t r_close(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  uint32_t k = w32_rd32(a[0] + 0x80);
  if (files[k]) fclose(files[k]);
  files[k] = 0;
  return 0;
}
static uint64_t r_open(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (io, name, flags)
  (void)c, (void)self;
  static uint32_t fn[7];
  if (!fn[0]) {
    fn[0] = w32_hostfn_new("ReadHeader", W32_STDCALL, 4, r_header, 0);
    fn[1] = w32_hostfn_new("ReadFrame", W32_STDCALL, 5, r_frame, 0);
    fn[2] = w32_hostfn_new("GetBufferSize", W32_STDCALL, 2, r_size, 0);
    fn[3] = w32_hostfn_new("SetInfo", W32_STDCALL, 5, r_none, 0);
    fn[4] = w32_hostfn_new("Idle", W32_STDCALL, 1, r_none, 0);
    fn[5] = w32_hostfn_new("Close", W32_STDCALL, 1, r_close, 0);
    fn[6] = w32_hostfn_new("BGControl", W32_STDCALL, 2, r_none, 0);
  }
  uint32_t k = 0;
  while (files[k]) k++;
  files[k] = fopen(w32_cstr(a[1]), "rb");
  if (!files[k]) return 0;
  for (int i = 0; i < 7; i++) w32_wr32(a[0] + 4 * (uint32_t)i, fn[i]);
  w32_wr32(a[0] + 0x80, k);
  return 1;
}

// --- PNG (8-bit RGBA, one IDAT) ---------------------------------------------------------------
static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n) {
  uint8_t h[8];
  be32(h, n);
  memcpy(h + 4, type, 4);
  fwrite(h, 1, 8, f);
  if (n) fwrite(d, 1, n, f);
  uint32_t crc = (uint32_t)crc32(crc32(0, h + 4, 4), d, n);
  be32(h, crc);
  fwrite(h, 1, 4, f);
}
// bgrx: the frame as BinkCopyToBuffer left it (BINKSURFACE32)
static int write_png(const char *path, const uint8_t *bgrx, uint32_t w, uint32_t h, uint32_t pitch) {
  size_t raw_n = (size_t)h * (1 + 4 * w);
  uint8_t *raw = malloc(raw_n), *z = malloc(compressBound(raw_n));
  for (uint32_t y = 0; y < h; y++) {
    uint8_t *o = raw + (size_t)y * (1 + 4 * w);
    const uint8_t *s = bgrx + (size_t)y * pitch;
    *o++ = 0;
    for (uint32_t x = 0; x < w; x++, s += 4) { *o++ = s[2]; *o++ = s[1]; *o++ = s[0]; *o++ = 255; }
  }
  uLongf zn = compressBound(raw_n);
  compress2(z, &zn, raw, raw_n, 6);
  FILE *f = fopen(path, "wb");
  if (!f) { free(raw); free(z); return -1; }
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  uint8_t ihdr[13];
  be32(ihdr, w);
  be32(ihdr + 4, h);
  ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;  // 8-bit RGBA
  fwrite(sig, 1, 8, f);
  chunk(f, "IHDR", ihdr, 13);
  chunk(f, "IDAT", z, (uint32_t)zn);
  chunk(f, "IEND", 0, 0);
  fclose(f);
  free(raw);
  free(z);
  return 0;
}

// Not cryptography: any byte that differs gives another number (linux/src/video.c's, and bink_play.c's).
static uint64_t hash(uint64_t h, const void *data, size_t n) {
  const uint8_t *p = data;
  size_t i = 0;
  for (; i + 8 <= n; i += 8) {
    uint64_t v;
    memcpy(&v, p + i, 8);
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 29;
  }
  for (; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
  return h;
}

// --- one file ---------------------------------------------------------------------------------
typedef struct {
  uint32_t hb, tr, w, h, frames, max, pixels, pcm, got;
  uint64_t pictures, sound, bytes;  // the hashes, and the sound's length
  double decode, copy;
} play;

static int open_one(int p, const char *path, play *v, uint32_t reader) {
  memset(v, 0, sizeof *v);
  uint32_t tracks = w32_galloc(4);
  bink(p, "BinkSetSoundTrack", 2, 1, tracks);
  bink(p, "BinkSetIOSize", 1, 0x40000);
  bink(p, "BinkSetIO", 1, reader);
  double t = now();
  v->hb = bink(p, "BinkOpen", 2, w32_gstr(path), GAME_OPEN_FLAGS);
  w32_gfree(tracks, 4);
  if (!v->hb) { fprintf(stderr, "bink_probe: %s: BinkOpen of %s failed\n", player_name[p], path); return 0; }
  t = now() - t;
  v->w = w32_rd32(v->hb);
  v->h = w32_rd32(v->hb + 4);
  v->frames = w32_rd32(v->hb + 8);
  uint32_t sum = w32_galloc(0x80), rate, div;
  bink(p, "BinkGetSummary", 2, v->hb, sum);
  rate = w32_rd32(sum + 12), div = w32_rd32(sum + 16);
  CHECK(v->w >= 32 && v->w <= 4096 && v->h >= 32 && v->h <= 4096 && v->frames && rate && div);
  CHECK(w32_rd32(sum) == v->w && w32_rd32(sum + 4) == v->h);
  w32_gfree(sum, 0x80);
  v->tr = bink(p, "BinkOpenTrack", 2, v->hb, bink(p, "BinkGetTrackID", 2, v->hb, 0));
  v->max = v->tr ? w32_rd32(v->tr + 12) : 0;
  if (!hashing)
    fprintf(stderr, "%s: opened in %.1f ms: %ux%u, %u frames at %u/%u; sound %u Hz, %u channels, %u bytes at most a frame\n",
            player_name[p], t * 1e3, v->w, v->h, v->frames, rate, div, v->tr ? w32_rd32(v->tr) : 0, v->tr ? w32_rd32(v->tr + 8) : 0, v->max);
  v->pixels = w32_galloc(4 * v->w * v->h);
  v->pcm = w32_galloc(v->max + 4);
  v->pictures = v->sound = 1;
  return 1;
}

static void frame_one(int p, play *v) {
  if (waiting) while (bink(p, "BinkWait", 1, v->hb)) { struct timespec s = {0, 1000000}; nanosleep(&s, 0); }
  double t = now();
  uint32_t skipped = bink(p, "BinkDoFrame", 1, v->hb);
  double t1 = now();
  uint32_t not_copied = bink(p, "BinkCopyToBuffer", 7, v->hb, v->pixels, 4 * v->w, v->h, 0, 0, GAME_COPY_FLAGS);
  v->decode += t1 - t;
  v->copy += now() - t1;
  CHECK(!skipped && !not_copied);
  v->got = v->tr ? bink(p, "BinkGetTrackData", 2, v->tr, v->pcm) : 0;
  CHECK(v->got <= v->max);
  v->pictures = hash(v->pictures, RC32_H(v->pixels), 4 * (size_t)v->w * v->h);
  v->sound = hash(v->sound, RC32_H(v->pcm), v->got);
  v->bytes += v->got;
  bink(p, "BinkNextFrame", 1, v->hb);
}

static void close_one(int p, play *v) {
  if (v->tr) bink(p, "BinkCloseTrack", 1, v->tr);
  if (v->hb) bink(p, "BinkClose", 1, v->hb);
  if (v->pixels) w32_gfree(v->pixels, 4 * v->w * v->h);
  if (v->pcm) w32_gfree(v->pcm, v->max + 4);
}

static void one(const char *path) {
  static uint32_t reader;
  if (!reader) reader = w32_hostfn_new("BINKIOOPEN", W32_STDCALL, 3, r_open, 0);
  play v[PLAYERS] = {{0}};
  int first = have[DLL] ? DLL : NATIVE, both = have[DLL] && have[NATIVE];
  for (int p = 0; p < PLAYERS; p++)
    if (have[p] && !open_one(p, path, &v[p], reader)) { fails++; both = 0; goto out; }
  uint32_t w = v[first].w, h = v[first].h, n = v[first].frames;
  if (both) CHECK(v[DLL].w == v[NATIVE].w && v[DLL].h == v[NATIVE].h && n == v[NATIVE].frames && v[DLL].max <= v[NATIVE].max);
  if ((uint32_t)max_frames < n) n = (uint32_t)max_frames;
  uint32_t pictures = 0, changes = 0, differ = 0;
  uint64_t samples = 0, off = 0, last = 0;
  int peak = 0, worst_pixel = 0, worst_sample = 0;
  double worst_db = INFINITY;
  for (uint32_t k = 0; k < n; k++) {
    for (int p = 0; p < PLAYERS; p++) if (have[p]) frame_one(p, &v[p]);
    const uint8_t *f = RC32_H(v[first].pixels);
    int lo = 1 << 20, hi = 0;
    for (size_t i = 0; i < 4 * (size_t)w * h; i += 4 * 37) {
      int l = f[i] + f[i + 1] + f[i + 2];
      if (l < lo) lo = l;
      if (l > hi) hi = l;
    }
    pictures += hi - lo > 48;
    uint64_t now_hash = hash(1, f, 4 * (size_t)w * h);
    changes += k && now_hash != last;
    last = now_hash;
    const int16_t *a = RC32_H(v[first].pcm);
    for (uint32_t i = 0; i < v[first].got / 2; i++) if (abs(a[i]) > peak) peak = abs(a[i]);
    if (png && (int)k == png_at && write_png(png, f, w, h, 4 * w)) fprintf(stderr, "bink_probe: cannot write %s\n", png);
    if (!both) continue;
    const uint8_t *g = RC32_H(v[NATIVE].pixels);
    if (memcmp(f, g, 4 * (size_t)w * h)) {
      double sse = 0;
      for (size_t i = 0; i < 4 * (size_t)w * h; i++) {
        int d = abs(f[i] - g[i]);
        sse += d * d;
        if (d > worst_pixel) worst_pixel = d;
      }
      double db = 10 * log10(255.0 * 255 * 3 * w * h / sse);
      if (db < worst_db) worst_db = db;
      differ++;
      if (verbose) fprintf(stderr, "  frame %u differs: %.1f dB\n", k + 1, db);
    }
    const int16_t *b = RC32_H(v[NATIVE].pcm);
    CHECK(v[DLL].got == v[NATIVE].got);
    for (uint32_t i = 0; i < v[DLL].got / 2 && v[DLL].got == v[NATIVE].got; i++, samples++) {
      int d = abs(a[i] - b[i]);
      off += d != 0;
      if (d > worst_sample) worst_sample = d;
    }
  }
  if (hashing)
    printf("%u frames %016llx sound %llu %016llx\n", n, (unsigned long long)v[first].pictures, (unsigned long long)v[first].bytes,
           (unsigned long long)v[first].sound);
  else {
    for (int p = 0; p < PLAYERS; p++)
      if (have[p]) fprintf(stderr, "%s: %.2f ms a frame, %.2f of it the copy\n", player_name[p], (v[p].decode + v[p].copy) * 1e3 / n, v[p].copy * 1e3 / n);
    fprintf(stderr, "%u frames: %u pictures, %u changed from the one before; %llu bytes of sound, peak %d\n", n, pictures, changes,
            (unsigned long long)v[first].bytes, peak);
    CHECK(pictures >= n - n / 8 && changes >= (n - 1) / 2);
    CHECK(!v[first].tr || peak > 64);
  }
  if (both) {
    printf("%s: %u of %u frames the same", path, n - differ, n);
    if (differ) printf(" (the worst %.1f dB, a value %d off)", worst_db, worst_pixel);
    printf("; sound: %llu of %llu samples the same", (unsigned long long)(samples - off), (unsigned long long)samples);
    if (off) printf(" (the others %d off at most)", worst_sample);
    printf("; %.2f and %.2f ms a frame\n", (v[DLL].decode + v[DLL].copy) * 1e3 / n, (v[NATIVE].decode + v[NATIVE].copy) * 1e3 / n);
    CHECK(!differ && worst_sample <= 1);
  }
out:
  for (int p = 0; p < PLAYERS; p++) if (have[p]) close_one(p, &v[p]);
  fflush(stdout);
}

static const char **paths;
static int npaths;
static void *run(void *arg) {
  C = rc32_thread_ctx();
  if (rc32_images_init(C)) { fprintf(stderr, "bink_probe: DllMain failed\n"); fails++; return arg; }
  for (int k = 0; k < npaths; k++) one(paths[k]);
  if (have[DLL]) rc32_images_fini();
  return arg;
}

int main(int argc, char **argv) {
  const char *dll = 0;
  int only = -1;
  paths = calloc((size_t)argc, sizeof *paths);
  for (int k = 1; k < argc; k++) {
    if (!strcmp(argv[k], "-v")) verbose = 1;
    else if (!strcmp(argv[k], "-wait")) waiting = 1;
    else if (!strcmp(argv[k], "-hash")) hashing = 1;
    else if (!strcmp(argv[k], "-native")) only = NATIVE;
    else if (!strcmp(argv[k], "-dll")) only = DLL;
    else if (!strcmp(argv[k], "-n") && k + 1 < argc) max_frames = atoi(argv[++k]);
    else if (!strcmp(argv[k], "-at") && k + 1 < argc) png_at = atoi(argv[++k]);
    else if (!strcmp(argv[k], "-png") && k + 1 < argc) png = argv[++k];
    else if (!dll) dll = argv[k];
    else paths[npaths++] = argv[k];
  }
  if (!npaths) {
    fprintf(stderr, "usage: bink_probe [-n frames] [-native|-dll] [-hash] [-png out.png] [-at frame] [-wait] [-v] <bink2w32.dll or -> <file.bk2>...\n");
    return 2;
  }
  if (rc32_mem_init()) return 1;
  w32_init();
  have[DLL] = strcmp(dll, "-") && only != NATIVE;
  have[NATIVE] = only != DLL && w32_bink_native();
  if (have[DLL]) {
    if (!&bink2w32_rc32_mod || !rc32_image_add(&bink2w32_rc32_mod, dll)) { fprintf(stderr, "cannot map %s\n", dll); return 2; }
  }
  if (!have[DLL] && !have[NATIVE]) { fprintf(stderr, "bink_probe: no player\n"); return 2; }
  if (have[DLL]) {
    if (rc32_images_bind()) { fprintf(stderr, "cannot bind the imports\n"); return 2; }
    bink_base = rc32_image_base("bink2w32.dll");
    // the static imports the seam has no shim for (a call to one would stop the game)
    for (int k = 0; verbose && k < *bink2w32_rc32_mod.imports_len; k++)
      if (!w32_import(bink2w32_rc32_mod.imports[k].name)) fprintf(stderr, "  no seam shim: %s\n", bink2w32_rc32_mod.imports[k].name);
  }
  // a large host stack, as the game's thread has (translated code nests deeper than x86 code)
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256u << 20);
  pthread_t t;
  if (pthread_create(&t, &at, run, 0)) return 1;
  pthread_join(t, 0);
  if (!hashing) fprintf(stderr, "%s\n", fails ? "bink_probe: FAILURES" : "bink_probe: OK");
  fflush(0);
  _exit(fails != 0);  // (the seam's threads)
}
