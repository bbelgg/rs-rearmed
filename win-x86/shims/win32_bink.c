// bink2w32.dll, the game's video player, without the DLL: the 14 functions the game imports of it, over the Mac
// edition's Bink library (shims/bink: FFmpeg's Bink 2 decoder), built for Linux as libRSBink.so beside the program.
// That library has the 64-bit ABI of the Mac game; this file has the 32-bit structures, the game's own reader (the
// functions its BinkSetIO callback fills in are the guest's), and nothing of a decoder.
//
// Where the library isn't there (the Mac, iPhone and iPad), or LP_NATIVE_BINK=0 says so, the game's imports are bound to
// the DLL's translation, when the program has it (native_bink in lp_main.c). With neither, no video opens.
//
// What the game does with it (its player class, one video at a time): BinkSetSoundTrack(1, {0}), BinkSetIOSize(256 KB),
// BinkSetIO(its reader), BinkOpen(name, 0x03084000), BinkGetTrackID and BinkOpenTrack of track 0, BinkGetSummary; then
// each frame BinkWait, BinkDoFrame, BinkCopyToBuffer into the texture it locked (0x80000003: the whole picture,
// 32 bits a pixel), BinkGetTrackData, BinkNextFrame. It reads a video's Width, Height and Frames, a track's Frequency,
// Channels and MaxSize, a summary's file rate.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../shims/bink/bink2_abi.h"
#include "win32_shims.h"

#ifdef __APPLE__
#define BINK_LIBRARY "libRSBink.dylib"
#else
#define BINK_LIBRARY "libRSBink.so"  // (in the program's folder, by its run path)
#endif

// --- the library ---------------------------------------------------------------------------------------------------
#define FUNCTIONS(F) F(BinkOpen) F(BinkClose) F(BinkSetIO) F(BinkDoFrame) F(BinkNextFrame) F(BinkWait) F(BinkCopyToBuffer) \
  F(BinkGetSummary) F(BinkOpenTrack) F(BinkCloseTrack) F(BinkGetTrackData) F(BinkGetTrackID) F(BinkGetError) F(RSBinkAsDll)
#define F(n) static __typeof__(&n) p_##n;
FUNCTIONS(F)
#undef F

int w32_bink_native(void) {
  static int on = -1;
  if (on >= 0) return on;
  void *lib = dlopen(BINK_LIBRARY, RTLD_NOW | RTLD_LOCAL);
#ifndef __APPLE__  // (where it is never there)
  if (!lib) fprintf(stderr, "w32: no video library: %s\n", dlerror());
#endif
  on = lib != 0;
#define F(n) if (on && !(p_##n = (__typeof__(&n))dlsym(lib, #n))) on = 0, fprintf(stderr, "w32: " BINK_LIBRARY " has no " #n "\n");
  FUNCTIONS(F)
#undef F
  if (on) p_RSBinkAsDll(1);
  return on;
}

// --- the 32-bit structures -----------------------------------------------------------------------------------------
enum {  // HBINK
  B_WIDTH = 0, B_HEIGHT = 4, B_FRAMES = 8, B_FRAMENUM = 0xc, B_LASTFRAMENUM = 0x10, B_FRAMERATE = 0x14, B_FRAMERATEDIV = 0x18,
  B_READERROR = 0x1c, B_OPENFLAGS = 0x20, B_FILEFLAGS = 0x24, B_IO = 0x100, B_SIZE = 0x300
};
enum {  // BINKIO, the reader: the game fills in the functions and keeps its own words from 0x80 on
  IO_READHEADER = 0, IO_SETINFO = 0xc, IO_CLOSE = 0x14, IO_BINK = 0x1c, IO_READERROR = 0x40
};
enum { T_FREQUENCY = 0, T_BITS = 4, T_CHANNELS = 8, T_MAXSIZE = 0xc, T_SIZE = 0x20 };  // BINKTRACK
enum { SUMMARY_SIZE = 0x7c, IO_BUFFER = 64 << 10 };

typedef struct { uint32_t g, buf; HBINK bink; } video;  // g: the guest's HBINK; buf: what the reader reads into
typedef struct { uint32_t g; HBINKTRACK track; } sound;
static video videos[8];
static sound sounds[8];
static uint32_t reader;               // BinkSetIO's, for the next BinkOpen
static _Thread_local rc_ctx *guest;   // the thread in a call of the library: the reader's functions run on it

static video *video_at(uint32_t g) {  // 0: a free one
  for (size_t k = 0; k < sizeof videos / sizeof videos[0]; k++)
    if (videos[k].g == g) return &videos[k];
  return 0;
}
static sound *sound_at(uint32_t g) {
  for (size_t k = 0; k < sizeof sounds / sizeof sounds[0]; k++)
    if (sounds[k].g == g) return &sounds[k];
  return 0;
}
static HBINK bink_of(rc_ctx *c) {  // the first argument's
  uint32_t g = w32_arg(c, 0);
  video *v = g ? video_at(g) : 0;
  guest = c;
  return v ? v->bink : 0;
}

static void refresh(uint32_t g, const BINK *b) {
  w32_wr32(g + B_WIDTH, b->Width);
  w32_wr32(g + B_HEIGHT, b->Height);
  w32_wr32(g + B_FRAMES, b->Frames);
  w32_wr32(g + B_FRAMENUM, b->FrameNum);
  w32_wr32(g + B_LASTFRAMENUM, b->LastFrameNum);
  w32_wr32(g + B_FRAMERATE, b->FrameRate);
  w32_wr32(g + B_FRAMERATEDIV, b->FrameRateDiv);
  w32_wr32(g + B_READERROR, b->ReadError);
  w32_wr32(g + B_OPENFLAGS, b->OpenFlags);
  w32_wr32(g + B_FILEFLAGS, b->FileFlags);
}

// --- the game's reader, as the library calls it -----------------------------------------------------------------------
static video *opening;
static video **io_video(BINKIO *io) { return (video **)io->_pad40; }  // (the reader's own words there)
static uint32_t io_call(const video *v, uint32_t fn, const uint32_t *a, int n) {
  fn = w32_rd32(v->g + B_IO + fn);
  return fn ? w32_guest_call(guest, fn, W32_STDCALL, 0, a, n, 0) : 0;
}
static uint64_t io_read(BINKIO *io, int64_t offset, void *dest, uint64_t size) {
  const video *v = *io_video(io);
  uint64_t done = 0;
  while (done < size) {
    uint32_t n = size - done < IO_BUFFER ? (uint32_t)(size - done) : IO_BUFFER;
    const uint32_t a[4] = {v->g + B_IO, offset < 0 ? ~0u : (uint32_t)(offset + (int64_t)done), v->buf, n};
    uint32_t got = io_call(v, IO_READHEADER, a, 4);
    if (got > n) got = n;
    memcpy((uint8_t *)dest + done, RC32_H(v->buf), got);
    done += got;
    if (got < n) break;
  }
  io->ReadError = w32_rd32(v->g + B_IO + IO_READERROR);
  return done;
}
static void io_set_info(BINKIO *io, void *buf, uint64_t bufsize, uint64_t filesize, uint32_t simulate) {
  const video *v = *io_video(io);
  (void)buf, (void)bufsize;
  const uint32_t a[5] = {v->g + B_IO, 0, 0, (uint32_t)filesize, simulate};
  io_call(v, IO_SETINFO, a, 5);
}
static void io_close(BINKIO *io) {
  const video *v = *io_video(io);
  const uint32_t a[1] = {v->g + B_IO};
  io_call(v, IO_CLOSE, a, 1);
}
static int32_t io_open(BINKIO *io, const char *name, uint32_t flags) {
  const uint32_t a[3] = {opening->g + B_IO, RC32_G(name), flags};
  if (!w32_guest_call(guest, reader, W32_STDCALL, 0, a, 3, 0)) return 0;
  w32_wr32(opening->g + B_IO + IO_BINK, opening->g);
  *io_video(io) = opening;
  io->ReadHeader = io_read;
  io->SetInfo = io_set_info;
  io->Close = io_close;
  return 1;
}

// --- the imports -----------------------------------------------------------------------------------------------------
static void drop(video *v) {
  w32_gfree(v->g, B_SIZE);
  w32_gfree(v->buf, IO_BUFFER);
  memset(v, 0, sizeof *v);
}
static void b_BinkOpen(rc_ctx *c) {  // (name, flags) -> HBINK
  uint32_t name = w32_arg(c, 0), flags = w32_arg(c, 1), g = 0;
  const char *why = 0;
  video *v = video_at(0);
  guest = c;
  if (!w32_bink_native()) why = "no video player";
  else if (!v || !name || !reader || !(flags & BINKIOPROCESSOR)) why = "not as the game opens one";
  else {
    v->g = w32_galloc(B_SIZE);
    v->buf = w32_galloc(IO_BUFFER);
    opening = v;
    if (v->g && v->buf) {
      p_BinkSetIO(io_open);
      v->bink = p_BinkOpen(w32_cstr(name), flags);
    }
    if (v->bink) refresh(g = v->g, v->bink);
    else why = p_BinkGetError(), drop(v);
  }
  if (why) fprintf(stderr, "w32: BinkOpen(\"%s\", 0x%x): %s\n", name ? w32_cstr(name) : "", flags, why);
  reader = 0;
  w32_ret(c, g, 2);
}
static void b_BinkClose(rc_ctx *c) {
  HBINK b = bink_of(c);
  if (b) p_BinkClose(b), drop(video_at(w32_arg(c, 0)));
  w32_ret(c, 0, 1);
}
static void b_BinkSetIO(rc_ctx *c) { reader = w32_arg(c, 0); w32_ret(c, 1, 1); }
static void b_BinkSetIOSize(rc_ctx *c) { w32_ret(c, 0, 1); }       // (the library reads ahead as it sees fit)
static void b_BinkSetSoundTrack(rc_ctx *c) { w32_ret(c, 1, 2); }   // (it plays none: BinkOpenTrack)
static void b_BinkDoFrame(rc_ctx *c) {
  HBINK b = bink_of(c);
  w32_ret(c, b ? (uint32_t)p_BinkDoFrame(b) : 0, 1);
}
static void b_BinkNextFrame(rc_ctx *c) {
  HBINK b = bink_of(c);
  if (b) p_BinkNextFrame(b), refresh(w32_arg(c, 0), b);
  w32_ret(c, 0, 1);
}
static void b_BinkWait(rc_ctx *c) {
  HBINK b = bink_of(c);
  w32_ret(c, b ? (uint32_t)p_BinkWait(b) : 0, 1);
}
static void b_BinkCopyToBuffer(rc_ctx *c) {  // (bink, bits, pitch, height, x, y, flags)
  HBINK b = bink_of(c);
  uint32_t bits = w32_arg(c, 1);
  w32_ret(c, b && bits ? (uint32_t)p_BinkCopyToBuffer(b, RC32_H(bits), (int32_t)w32_arg(c, 2), w32_arg(c, 3), w32_arg(c, 4),
                                                       w32_arg(c, 5), w32_arg(c, 6)) : 1, 7);
}
static void b_BinkGetSummary(rc_ctx *c) {
  HBINK b = bink_of(c);
  uint32_t g = w32_arg(c, 1);
  if (b && g) {
    BINKSUMMARY s;
    p_BinkGetSummary(b, &s);
    const uint32_t words[10] = {s.Width, s.Height, s.TotalTime, s.FileFrameRate, s.FileFrameRateDiv,
                                s.FrameRate, s.FrameRateDiv, s.TotalOpenTime, s.TotalFrames, s.TotalPlayedFrames};
    memset(RC32_H(g), 0, SUMMARY_SIZE);
    memcpy(RC32_H(g), words, sizeof words);
  }
  w32_ret(c, 0, 2);
}
static void b_BinkGetTrackID(rc_ctx *c) {
  HBINK b = bink_of(c);
  w32_ret(c, b ? p_BinkGetTrackID(b, w32_arg(c, 1)) : 0, 2);
}
static void b_BinkOpenTrack(rc_ctx *c) {  // (bink, track index) -> HBINKTRACK
  HBINK b = bink_of(c);
  sound *t = sound_at(0);
  HBINKTRACK track = b && t ? p_BinkOpenTrack(b, w32_arg(c, 1)) : 0;
  uint32_t g = track ? w32_galloc(T_SIZE) : 0;
  if (g) {
    *t = (sound){g, track};
    w32_wr32(g + T_FREQUENCY, track->Frequency);
    w32_wr32(g + T_BITS, 16);
    w32_wr32(g + T_CHANNELS, track->Channels);
    w32_wr32(g + T_MAXSIZE, track->MaxSize);
  }
  w32_ret(c, g, 2);
}
static void b_BinkCloseTrack(rc_ctx *c) {
  sound *t = w32_arg(c, 0) ? sound_at(w32_arg(c, 0)) : 0;
  if (t) {
    p_BinkCloseTrack(t->track);
    w32_gfree(t->g, T_SIZE);
    memset(t, 0, sizeof *t);
  }
  w32_ret(c, 0, 1);
}
static void b_BinkGetTrackData(rc_ctx *c) {  // (track, buffer of MaxSize) -> the bytes of this frame's sound
  sound *t = w32_arg(c, 0) ? sound_at(w32_arg(c, 0)) : 0;
  uint32_t dest = w32_arg(c, 1);
  guest = c;
  w32_ret(c, t && dest ? p_BinkGetTrackData(t->track, RC32_H(dest), t->track->MaxSize) : 0, 2);
}

#define B(n, w) {"_" #n "@" #w, b_##n}
static const w32_export bink[] = {
    B(BinkOpen, 8), B(BinkSetIO, 4), B(BinkSetIOSize, 4), B(BinkSetSoundTrack, 8), B(BinkClose, 4),
    B(BinkCloseTrack, 4), B(BinkCopyToBuffer, 28), B(BinkDoFrame, 4), B(BinkGetSummary, 8), B(BinkGetTrackData, 8),
    B(BinkGetTrackID, 8), B(BinkNextFrame, 4), B(BinkOpenTrack, 8), B(BinkWait, 4),
};
W32_DLL(w32_dll_bink2w32, "bink2w32.dll", bink, 0);
