// rs-rearmed --video FILE: one of the game's Bink videos (a .bk2 file) decoded through the library that plays them in
// this program, and a line for each frame with a hash of its planes and of its block of sound: the project's, or with
// RS_NATIVE_BINK=0 the game's own (on x86-64 RAD's code, on arm64 its translation). The same lines from two are the same
// pictures and the same sound (linux/video_test.py compares them). A developer's: nothing of the game runs, and there is
// no window and no sound.
//
// The library is called as the game calls it: its open flags, no sound tracks named, reads of 256 KB, a reader of the
// caller's own (BinkSetIO), a frame's planes in buffers registered with it, the sound asked for frame by frame. The
// file is streamed, a thread of the library's reading ahead, at the video's own pace; or, with --video-preload, read
// whole first, with no thread, and decoded as fast as it goes. --video-sound FILE writes the sound's samples too.
#define _GNU_SOURCE
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../../shims/bink/bink2_abi.h"
#include "rsl.h"

#define P(p) ((uint64_t)(uintptr_t)(p))

#if defined(__x86_64__)
static void on_a_stack(void (*fn)(void *), void *arg) { fn(arg); }
static uint64_t call_at(uint64_t at, uint64_t a, uint64_t b, uint64_t c) {
  return ((uint64_t (*)(uint64_t, uint64_t, uint64_t))(uintptr_t)at)(a, b, c);
}
#else
void rcapp_on_big_stack(void (*fn)(void *), void *arg);  // tools/ws7/recomp/app/seam_platform.c
uint64_t rc_call_guest(uint64_t fn, const uint64_t *ints, int nint, const uint64_t *dbls, int ndbl, uint64_t *xmm0);
static void on_a_stack(void (*fn)(void *), void *arg) { rcapp_on_big_stack(fn, arg); }
static uint64_t call_at(uint64_t at, uint64_t a, uint64_t b, uint64_t c) {
  const uint64_t args[3] = {a, b, c};
  return rc_call_guest(at, args, 3, NULL, 0, NULL);
}
#endif

static uint64_t bink(const char *name, uint64_t a, uint64_t b, uint64_t c) {
  int native = rsl_bink_native();
  uint64_t at = P(native ? rsl_shim_function(RSL_BINK, name) : rsl_bink_symbol(name));
  if (!at) {
    printf("video: the Bink library has no %s\n", name);
    fflush(NULL);
    _exit(1);
  }
  return native ? ((uint64_t (*)(uint64_t, uint64_t, uint64_t))(uintptr_t)at)(a, b, c) : call_at(at, a, b, c);
}

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// --- the reader: one file, read by the opening thread and then by the library's -----------------------------------
static int g_fd = -1;
static int64_t g_at;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static uint64_t read_header(BINKIO *io, int64_t offset, void *dest, uint64_t size) {  // offset -1: from the last read's end
  (void)io;
  uint64_t got = 0;
  pthread_mutex_lock(&g_lock);
  if (offset >= 0) g_at = offset;
  while (got < size) {
    ssize_t n = pread(g_fd, (char *)dest + got, size - got, g_at);
    if (n <= 0) break;
    got += (uint64_t)n, g_at += n;
  }
  pthread_mutex_unlock(&g_lock);
  return got;
}
static uint64_t read_frame(BINKIO *io, uint32_t frame, int64_t offset, void *dest, uint64_t size) {
  (void)frame;
  return read_header(io, offset, dest, size);
}
static uint64_t buffer_size(BINKIO *io, uint64_t size) { return (void)io, size; }
static void set_info(BINKIO *io, void *buf, uint64_t size, uint64_t file, uint32_t simulate) {
  (void)io, (void)buf, (void)size, (void)file, (void)simulate;
}
static uint32_t idle(BINKIO *io) { return (void)io, 0; }
static int32_t background(BINKIO *io, uint32_t control) { return (void)io, (void)control, 0; }
static void close_file(BINKIO *io) {
  (void)io;
  close(g_fd);
  g_fd = -1;
}
static int32_t open_file(BINKIO *io, const char *name, uint32_t flags) {
  (void)flags;
  g_fd = open(name, O_RDONLY | O_CLOEXEC);
  if (g_fd < 0) return 0;
  g_at = 0;
  io->ReadHeader = read_header, io->ReadFrame = read_frame, io->GetBufferSize = buffer_size, io->SetInfo = set_info;
  io->Idle = idle, io->Close = close_file, io->BGControl = background;
  return 1;
}

// Not cryptography: any plane or block of sound that differs gives another number.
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

typedef struct {
  const char *file, *samples;
  int preload, status;
} job;

static size_t rows_of(const BINKFRAMEBUFFERS *fb, int plane) {  // (1 and 2 are the half size ones, cR and cB)
  return plane == 1 || plane == 2 ? fb->cRcBBufferHeight : fb->YABufferHeight;
}

static void decode(void *arg) {
  job *j = arg;
  j->status = 1;
  bink("_BinkSetSoundTrack", 0, 0, 0);
  bink("_BinkSetIOSize", 0x40000, 0, 0);
  bink("_BinkSetIO", P(open_file), 0, 0);
  // the game's flags: BINKIOPROCESSOR, BINKIOSIZE, BINKSNDTRACK and 0x80000 (one bink2_abi.h has no name for), and
  // BINKPRELOADALL for a video it reads whole
  BINK *b = (BINK *)(uintptr_t)bink("_BinkOpen", P(j->file), j->preload ? 0x03086000u : 0x03084000u, 0);
  if (!b) {
    const char *why = (const char *)(uintptr_t)bink("_BinkGetError", 0, 0, 0);
    printf("video: %s could not be opened: %s\n", j->file, why && *why ? why : "no reason given");
    return;
  }
  static BINKFRAMEBUFFERS fb;
  bink("_BinkGetFrameBuffersInfo", P(b), P(&fb), 0);
  uint32_t frames = b->Frames;
  printf("video: %ux%u, %u frames at %u/%u, %u tracks of sound, planes of %ux%u\n", b->Width, b->Height, frames, b->FrameRate,
         b->FrameRateDiv, b->NumTracks, fb.YABufferWidth, fb.YABufferHeight);
  for (int i = 0; i < fb.TotalFrames && i < BINK_MAX_FRAMEBUFFERS; i++) {
    BINKPLANE *p = &fb.Frames[i].YPlane;
    for (int k = 0; k < 5; k++) {
      if (!p[k].Allocate) continue;
      p[k].BufferPitch = k == 1 || k == 2 ? fb.cRcBBufferWidth : fb.YABufferWidth;
      size_t n = (p[k].BufferPitch * rows_of(&fb, k) + 255) & ~(size_t)255;
      p[k].Buffer = aligned_alloc(256, n);
      if (!p[k].Buffer) abort();
      memset(p[k].Buffer, 0, n);
    }
  }
  bink("_BinkRegisterFrameBuffers", P(b), P(&fb), 0);
  BINKTRACK *track = NULL;
  uint8_t *sound = NULL;
  if (b->NumTracks) track = (BINKTRACK *)(uintptr_t)bink("_BinkOpenTrack", P(b), bink("_BinkGetTrackID", P(b), 0, 0), 0);
  if (track) {
    printf("sound: %u Hz, %u channels, blocks of %u bytes at most\n", track->Frequency, track->Channels, track->MaxSize);
    sound = malloc(track->MaxSize + 64);
    if (!sound) abort();
  }
  FILE *samples = track && j->samples ? fopen(j->samples, "wb") : NULL;
  uint64_t bytes = 0, all[2] = {1, 1};
  double spent = 0, worst = 0;
  for (uint32_t f = 1; f <= frames; f++) {
    while (!j->preload && (int32_t)bink("_BinkWait", P(b), 0, 0)) sched_yield();
    double t = now();
    bink("_BinkDoFrame", P(b), 0, 0);
    uint32_t got = track ? (uint32_t)bink("_BinkGetTrackData", P(track), P(sound), track->MaxSize) : 0;
    t = now() - t, spent += t;
    if (t > worst) worst = t;
    uint64_t h[2] = {1, 0};
    const BINKPLANE *p = &fb.Frames[fb.FrameNum].YPlane;
    for (int k = 0; k < 5; k++)
      if (p[k].Buffer) h[0] = hash(h[0], p[k].Buffer, p[k].BufferPitch * rows_of(&fb, k));
    if (got) h[1] = hash(1, sound, got), bytes += got;
    if (samples) fwrite(sound, 1, got, samples);
    for (int k = 0; k < 2; k++) all[k] = hash(all[k], &h[k], 8);
    printf("frame %u %016llx sound %u %016llx\n", f, (unsigned long long)h[0], got, (unsigned long long)h[1]);
    bink("_BinkNextFrame", P(b), 0, 0);
  }
  int error = b->ReadError != 0;
  if (track) bink("_BinkCloseTrack", P(track), 0, 0);
  bink("_BinkClose", P(b), 0, 0);
  printf("video: %u frames %016llx, %llu bytes of sound %016llx%s\n", frames, (unsigned long long)all[0],
         (unsigned long long)bytes, (unsigned long long)all[1], error ? ", with a read error" : "");
  if (samples) fclose(samples);
  fprintf(stderr, "video: decoded in %.2f s, %.0f frames a second, the slowest frame %.1f ms, by %s library\n", spent,
          spent > 0 ? frames / spent : 0, worst * 1e3, rsl_bink_native() ? "the project's" : "the game's own");
  j->status = error;
}

int rsl_video(const char *file, int preload, const char *samples) {
  job j = {file, samples, preload, 1};
  if (!rsl_bink_native() && !rsl_bink_symbol("_BinkOpen")) {
    printf("video: no Bink library, so nothing to decode with\n");
    return 1;
  }
  on_a_stack(decode, &j);
  return j.status;
}
