// msvcr100's files, native: the FILE streams, and what the game asks about files and folders by name, over the seam's
// own files (win32_kfile.c). Bound for every module as the math functions are (rc32_override_add).
//
// Nobody but the CRT looks into a FILE, by what the images import: the game gets one from fopen, _fsopen, fopen_s,
// _wfopen_s or __iob_func and hands it back, and asks for neither of the two functions that the getc and putc macros
// need. msvcp100's file buffer takes the addresses of its _base, _ptr and _cnt; they stay 0 here, so it goes through
// fgetc, fputc and ungetc, which are here too. So a stream is the host's, and the guest's FILE (32 bytes in the window,
// or _iob's first three) says which: its place is its number.
//
// This group comes whole or not at all: a FILE of the CRT's own is an index into its private table of files, which a
// native fread can't read, and the other way round. A stream that was not made here goes to the translated export as it
// came, in every function, so one can stay the CRT's: fopen has it open what isn't written here (an encoding, a
// temporary file, a mode it doesn't know, for which it calls the invalid parameter handler). File numbers tell the two
// apart as well: the CRT's are 0 to 2047, a native stream's are above them (FILE_NUMBERS).
//
// The rules are msvcr100's, as it answers (win-x86/crt/tests: pair_probe's lines, file_probe's random calls), also
// where Wine's pair differs: buffers of 4 KB, written when the next character has no room; text reads CR LF as LF,
// stops at a Ctrl-Z and writes LF as CR LF; an append goes to the file's end with the first character that waits, and
// at each write; a stream open for both needs a seek or a flush between a write and a read. ftell in text counts two
// bytes for each LF of what is buffered: exact in a file whose lines all end in CR LF, and off, by what msvcr100 is
// off, in any other.
//
// LP_NATIVE_FILES=0: the exports run translated. =check: a file opened to be read alone is opened by the CRT as well,
// each call on it is made by both and what differs is logged; so are the questions about a file by name. On Apple's
// systems they are off until somebody has run them there: LP_NATIVE_FILES=1 turns them on.
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "rc32.h"
#include "rc_file.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

// win32_kfile.c
uint32_t w32_file_open(rc_ctx *c, const char *win, uint32_t access, uint32_t disp);
int64_t w32_file_get(rc_ctx *c, uint32_t h, void *buf, uint32_t n);
int w32_fd_put(rc_ctx *c, int fd, const void *buf, size_t n);
int w32_file_host_fd(uint32_t h);
int w32_file_done(uint32_t h);
int w32_file_look(rc_ctx *c, const char *win, struct stat *st, char *drive, int *root);
int w32_file_delete(rc_ctx *c, const char *win);
int w32_dir_make(rc_ctx *c, const char *win);
int w32_file_move(rc_ctx *c, const char *a, const char *b);
void w32_cwd(char *out, size_t n);
rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c

#define NSTREAM 512  // _getmaxstdio
#define BUFSIZE 4096
#define SEEK_BLOCK 512  // what msvcr100 reads first after a seek
#define FILE_NUMBERS 4096  // _fileno of a native stream k (0 to 2 keep theirs)
#define W32_EBADF 9
#define W32_EMFILE 24
#define W32_ENOENT 2
enum { NONE, READING, WRITING };
typedef struct {
  pthread_mutex_t mu;  // recursive: _lock_file
  uint32_t h;          // the seam's handle; 0 for the standard streams
  int fd;              // the host's descriptor
  uint8_t used;        // 1: open; 2: being opened
  uint8_t text, rd, wr, app, tty, nobuf, eof, err;
  uint8_t stop;        // a Ctrl-Z was read: no more, until a seek or a question where the file is
  uint8_t zed;         // one was read in a file open for reading alone: ftell counts it from then on
  uint8_t tail;        // the block in buf started with the LF of a CR LF whose CR ended the one before
  int state;
  uint32_t pos, len;   // reading: the next character and the end, as the guest sees them; writing: 0 and what waits
  uint32_t cap;        // of buf, as msvcr100 has it
  uint8_t given;       // cap was set with setvbuf
  uint8_t less;        // the next block is one of SEEK_BLOCK bytes: the last call was a seek
  uint32_t raw;        // reading: how many of the file's bytes the block in buf was
  uint8_t *buf;        // cap bytes
  uint32_t twin;       // a check: the CRT's own FILE on the same file
} stream;
static stream st[NSTREAM];
static pthread_mutex_t open_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t files, iob;  // the guest's FILEs: 3 and up here, 0 to 2 in msvcr100's _iob
static int checking;

static inline int ret(rc_ctx *c, uint32_t v) {  // the result, and the export's `ret`
  c->r[0] = v;
  w32_crt_ret(c);
  return 1;
}

// msvcr100's errno for a Win32 error; reading and writing take a refused access for a wrong file number
static int errno_of(uint32_t e) {
  switch (e) {
    case 2: case 3: case 15: case 18: case 53: case 67: case 161: return W32_ENOENT;
    case 5: case 19: case 21: case 31: case 32: case 33: case 65: case 82: case 83: case 108: return 13;  // EACCES
    case 4: return W32_EMFILE;
    case 6: return W32_EBADF;
    case 8: case 14: return 12;    // ENOMEM
    case 80: case 183: return 17;  // EEXIST
    case 112: return 28;           // ENOSPC
    case 145: return 41;           // ENOTEMPTY
  }
  return W32_EINVAL;
}
static int last_errno(rc_ctx *c) { return errno_of(*w32_teb(c, RC32_TEB_LASTERR)); }
static void io_errno(rc_ctx *c) {
  w32_crt_errno(c, *w32_teb(c, RC32_TEB_LASTERR) == W32_ERROR_ACCESS_DENIED ? W32_EBADF : last_errno(c));
}

// --- streams ---------------------------------------------------------------------------------------------
static uint32_t guest_of(int k) { return (k < 3 ? iob : files) + 32 * (uint32_t)k; }
// The stream behind a FILE, locked, or 0: one not made here. One that was closed is there too: nothing can be done with
// it
static stream *lock_of(uint32_t g) {
  uint32_t k = g - iob < 96 ? (g - iob) / 32 : g - files < 32 * NSTREAM ? (g - files) / 32 : NSTREAM;
  if (k >= NSTREAM) return 0;
  pthread_mutex_lock(&st[k].mu);
  return &st[k];
}
static stream *lock_number(uint32_t n) {
  return n < 3 ? lock_of(guest_of((int)n)) : n - FILE_NUMBERS < NSTREAM ? lock_of(guest_of((int)(n - FILE_NUMBERS))) : 0;
}
static uint32_t number_of(const stream *s) { return (uint32_t)(s - st) < 3 ? (uint32_t)(s - st) : FILE_NUMBERS + (uint32_t)(s - st); }
static void unlock(stream *s) { pthread_mutex_unlock(&s->mu); }
static void flags_out(const stream *s) {  // the guest's FILE as msvcr100 would show it, for one who looks at _flag
  uint32_t f = !s->used ? 0 : (s->rd && s->wr ? 0x80 : s->rd ? 1 : 2) | (s->eof ? 0x10 : 0) | (s->err ? 0x20 : 0);
  if (s->used && s->rd && s->wr) f |= s->state == READING ? 1 : s->state == WRITING ? 2 : 0;
  w32_wr32(guest_of((int)(s - st)) + 12, f);
}
static off_t where(const stream *s) { return s->tty ? 0 : rc_file_lseek(s->fd, 0, SEEK_CUR); }

// --- writing
static int put_all(rc_ctx *c, stream *s, const uint8_t *p, size_t n) {  // LF as CR LF in text
  if (s->app && !s->tty) rc_file_lseek(s->fd, 0, SEEK_END);
  int r = 0;
  if (!s->text) {
    r = w32_fd_put(c, s->fd, p, n);
  } else {
    uint8_t t[2 * BUFSIZE];
    for (size_t k = 0; k < n && !r;) {
      size_t m = 0;
      for (; k < n && m < sizeof t - 1; k++) {
        if (p[k] == '\n') t[m++] = '\r';
        t[m++] = p[k];
      }
      r = w32_fd_put(c, s->fd, t, m);
    }
  }
  if (r) io_errno(c), s->err = 1;
  return r;
}
static int flush_out(rc_ctx *c, stream *s) {  // what waits is gone, written or not
  if (s->state != WRITING) return 0;
  uint32_t n = s->len;
  s->len = 0;
  if (n && s->rd && !s->nobuf) s->state = NONE;  // (one without a buffer waits for a seek before it is read)
  return n ? put_all(c, s, s->buf, n) : 0;
}
static int room(stream *s) { return s->buf || (s->buf = malloc(BUFSIZE > s->cap ? BUFSIZE : s->cap)) ? 0 : -1; }

static int start_write(rc_ctx *c, stream *s) {
  if (s->state == WRITING) return 0;
  if (!s->used || !s->wr) {
    w32_crt_errno(c, W32_EBADF);
    s->err = 1;
    return -1;
  }
  if ((s->state == READING && !s->eof) || room(s)) {
    s->err = 1;
    return -1;
  }
  s->state = WRITING;
  s->pos = s->len = 0;
  s->eof = 0;
  return 0;
}
static size_t out(rc_ctx *c, stream *s, const uint8_t *p, size_t n) {  // how many of p's characters went
  size_t k = 0;
  int was = s->state;
  if (!n) return 0;
  if (s->state == READING && s->pos < s->len) {  // (a mistake msvcr100 doesn't see: it goes over what was read, and is lost)
    k = s->len - s->pos < n ? s->len - s->pos : n;
    memcpy(s->buf + s->pos, p, k);
    s->pos += (uint32_t)k;
    if (k == n) return n;
  }
  if (start_write(c, s)) return k;
  while (k < n) {
    if (s->len == s->cap || (n - k >= s->cap && s->len)) {
      if (s->len < s->cap) {  // the buffer is filled up first
        uint32_t m = s->cap - s->len;
        memcpy(s->buf + s->len, p + k, m);
        s->len += m;
        k += m;
        continue;
      }
      if (flush_out(c, s)) return k;
      s->state = WRITING;
      continue;
    }
    if (n - k >= s->cap) {  // whole blocks past the buffer
      size_t m = (n - k) / s->cap * s->cap;
      if (put_all(c, s, p + k, m)) {
        if (s->rd) s->state = s->nobuf ? was : NONE;
        return k;
      }
      k += m;
      if (k == n && s->rd) s->state = s->nobuf ? was : NONE;
      continue;
    }
    // msvcr100 goes to an appended file's end with the first character that waits: ftell counts from there
    if (s->app && !s->len && !s->tty) rc_file_lseek(s->fd, 0, SEEK_END);
    uint32_t m = s->cap - s->len < n - k ? s->cap - s->len : (uint32_t)(n - k);
    memcpy(s->buf + s->len, p + k, m);
    s->len += m;
    k += m;
  }
  if ((s->nobuf || s->tty) && s->len && flush_out(c, s)) return 0;
  return n;
}

// --- reading
static int start_read(rc_ctx *c, stream *s) {
  if (s->state == READING) return 0;
  if (!s->used) w32_crt_errno(c, W32_EBADF);
  if (!s->used || !s->rd || s->state == WRITING) {
    s->err = 1;
    return -1;
  }
  s->state = READING;
  s->pos = s->len = 0;
  return 0;
}
static int64_t get_raw(rc_ctx *c, stream *s, void *p, uint32_t n) {
  return s->h ? w32_file_get(c, s->h, p, n) : 0;  // the console's input reads as empty, as in the seam
}
// The next characters of the file into p, up to n of them, from a block of n bytes: how many, 0 at the end, or -1. In
// text the block's CR LFs become LFs, and it may be shorter; its last byte is a CR whose LF is still in the file: only
// that LF counts, and it comes with the next block
static int64_t get(rc_ctx *c, stream *s, uint8_t *p, uint32_t n) {
  if (s->text && s->stop) return 0;
  int64_t got = get_raw(c, s, p, n);
  s->raw = got > 0 ? (uint32_t)got : 0;
  if (got < 0) io_errno(c);
  if (got <= 0 || !s->text) return got;
  s->tail = p[0] == '\n';
  uint32_t k = 0, m = (uint32_t)got, o = 0;
  while (k < m) {
    uint8_t *q = memchr(p + k, '\r', m - k), *z = memchr(p + k, 0x1a, (q ? (size_t)(q - p) : m) - k);
    uint32_t end = z ? (uint32_t)(z - p) : q ? (uint32_t)(q - p) : m;  // what stands before a CR or a Ctrl-Z
    if (o != k) memmove(p + o, p + k, end - k);
    o += end - k;
    k = end;
    if (z) {
      s->stop = 1;
      break;
    }
    if (!q) break;
    uint8_t next = 0;
    if (++k < m) {
      if (p[k] != '\n') p[o++] = '\r';  // (an LF is copied with what follows it)
      continue;
    }
    if (get_raw(c, s, &next, 1) != 1) {
      p[o++] = '\r';
    } else if (next == '\n' && !o) {
      p[o++] = '\n';  // (a block of this CR alone)
      s->raw++;
    } else {
      rc_file_lseek(s->fd, -1, SEEK_CUR);
      if (next != '\n') p[o++] = '\r';
    }
  }
  return o;
}
static int ended(stream *s, int64_t r) {
  if (r < 0) s->err = 1;
  else s->eof = 1;
  return -1;
}
static uint32_t block(const stream *s) { return s->less ? SEEK_BLOCK : s->cap; }
static int fill(rc_ctx *c, stream *s) {  // 0, or -1 at the end or with an error
  if (room(s)) return ended(s, -1);
  int64_t n = get(c, s, s->buf, block(s));
  if (n > 0) s->less = 0;
  if (n > 0 && s->stop && s->text && !s->wr) s->zed = 1;
  s->pos = 0;
  s->len = n > 0 ? (uint32_t)n : 0;
  return n > 0 ? 0 : ended(s, n);
}
static int in(rc_ctx *c, stream *s) {  // the next character, or -1
  if (start_read(c, s) || (s->pos == s->len && fill(c, s))) return -1;
  return s->buf[s->pos++];
}
static size_t in_n(rc_ctx *c, stream *s, uint8_t *p, size_t n) {
  size_t k = 0;
  while (k < n) {
    uint32_t have = s->state == READING ? s->len - s->pos : 0;
    if (have) {
      uint32_t m = have < n - k ? have : (uint32_t)(n - k);
      memcpy(p + k, s->buf + s->pos, m);
      s->pos += m;
      k += m;
    } else if (n - k >= block(s) && s->used && (s->state != WRITING || !s->len)) {
      // whole blocks into the caller's memory: to msvcr100 the stream isn't being read then, and may be written next
      size_t m = (n - k) / block(s) * block(s);
      int64_t r = get(c, s, p + k, m > 0x40000000 ? 0x40000000 : (uint32_t)m);
      s->pos = s->len = 0;
      if (r <= 0) {
        ended(s, r);
        break;
      }
      k += (size_t)r;
    } else if (start_read(c, s) || fill(c, s)) {
      break;
    }
  }
  return k;
}
static int back(stream *s, const uint8_t *p, uint32_t n) {  // n characters before the next one; -1: no room
  if (!s->used || !s->rd || s->state == WRITING || room(s)) return -1;
  if (s->pos < n) {
    if (s->pos < s->len) return -1;
    s->pos = s->len = n;
  }
  s->pos -= n;
  memcpy(s->buf + s->pos, p, n);
  s->state = READING;
  s->eof = 0;
  return 0;
}

// --- where it is
static uint32_t lines(const uint8_t *p, uint32_t n) {
  uint32_t k = 0;
  for (const uint8_t *e = p + n; (p = memchr(p, '\n', (size_t)(e - p))); p++) k++;
  return k;
}
static int64_t tell(rc_ctx *c, stream *s) {
  off_t at = where(s);
  if (!s->used || at < 0) {
    w32_crt_errno(c, s->used ? W32_EINVAL : W32_EBADF);
    return -1;
  }
  s->stop = 0;
  if (s->state == WRITING) return at + s->len + (s->text ? lines(s->buf, s->len) : 0);
  if (s->pos == s->len) return at;
  if (!s->text || s->nobuf) return at - (s->len - s->pos);  // (nor are LFs counted without a buffer)
  // Where the block began, and from there what was read, each LF as two bytes. In the file's last block msvcr100 counts
  // back from the end the same way, and one more for a Ctrl-Z (in a file that isn't open for writing as well). It takes
  // a block of few characters for one read after a seek, also when a Ctrl-Z cut it short
  struct stat x;
  int64_t from = at - (s->len <= SEEK_BLOCK && !s->given ? SEEK_BLOCK : s->raw) - s->tail;
  if (!rc_file_fstat(s->fd, &x) && x.st_size == at)
    from = at - s->len - lines(s->buf, s->len) - s->zed;
  return from + s->pos + lines(s->buf, s->pos);
}
// ftell's: 32 bits of it, and none (with no errno) where the file's own place has the 32nd bit set
static int32_t tell32(rc_ctx *c, stream *s) {
  int64_t at = tell(c, s);
  return at == -1 || (int32_t)where(s) < 0 ? -1 : (int32_t)at;
}
// again: rewind's, which is no seek to msvcr100
static int seek(rc_ctx *c, stream *s, int64_t to, uint32_t whence, int again) {
  s->eof = 0;
  if (whence == 1) to += tell(c, s), whence = 0;
  flush_out(c, s);
  s->pos = s->len = 0;
  if (s->rd && s->wr) s->state = NONE;
  else if (s->rd && s->buf && !s->given && !again) s->less = 1;
  if (!s->used || (!s->tty && rc_file_lseek(s->fd, to, whence ? SEEK_END : SEEK_SET) < 0)) {
    w32_crt_errno(c, s->used ? W32_EINVAL : W32_EBADF);
    return -1;
  }
  s->stop = 0;
  return 0;
}
static int flush1(rc_ctx *c, stream *s) {
  int r = flush_out(c, s);
  s->pos = s->len = 0;  // (msvcr100 drops what it had read)
  return r;
}

// --- a check: the CRT's own stream beside ours -----------------------------------------------------------
static void differs(const char *what, const char *how, const char *name) {
  static long bad;
  if (__atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED) <= 50)
    fprintf(stderr, "lp: LP_NATIVE_FILES=check: %s %s: %s\n", what, name, how);
}
static void counted(void) {
  static long total;
  long n = __atomic_add_fetch(&total, 1, __ATOMIC_RELAXED);
  if (n == 1000 || !(n % 100000)) fprintf(stderr, "lp: LP_NATIVE_FILES=check: %ld calls made by both\n", n);
}
static uint32_t errno_now(rc_ctx *c) {
  static uint32_t fn;
  if (!fn) fn = rc32_image_export(rc32_image_base("msvcr100.dll"), "_errno");
  return w32_rd32(rc32_call(c, fn, 0, 0, 0, 0, 0));
}
// The translated export with these arguments; c is as it was afterwards but for its result
static uint32_t crt_call(rc_ctx *c, const char *name, const uint32_t *a, int n) {
  uint32_t esp = (uint32_t)c->r[4], sp = esp, to = c->ret_to;
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, 0xfffffff0u);
  c->r[4] = sp;
  rc32_image_translated("msvcr100.dll", name)(c);
  c->r[4] = esp;
  c->ret_to = to;
  return (uint32_t)c->r[0];
}

// --- opening ---------------------------------------------------------------------------------------------
// "r", "w" or "a", then any of + b t c n S R, each once and one of a pair alone; 0: the CRT is to say
static int mode_of(const char *m, stream *s) {
  static const char flags[] = "+btcnSR";
  char k = *m++;
  int seen = 0;
  if (k != 'r' && k != 'w' && k != 'a') return 0;
  for (const char *p; *m; m++) {
    if (!(p = strchr(flags, *m)) || seen & 1 << (p - flags)) return 0;
    seen |= 1 << (p - flags);
  }
  if ((seen & 6) == 6 || (seen & 0x18) == 0x18 || (seen & 0x60) == 0x60) return 0;
  s->rd = k == 'r' || seen & 1;
  s->wr = k != 'r' || seen & 1;
  s->app = k == 'a';
  s->text = !(seen & 2);  // (_fmode is text: the game doesn't set it)
  return k;
}
// A new stream on a file: 1 and its FILE in *g, or 0 there with errno set; 0: the CRT is to open it
static int open_stream(rc_ctx *c, const char *name, const char *mode, uint32_t *g) {
  stream o = {0};
  int m = mode_of(mode, &o), k = 3;
  if (!m || !*name) return 0;
  *g = 0;
  pthread_mutex_lock(&open_mu);
  while (k < NSTREAM && __atomic_load_n(&st[k].used, __ATOMIC_ACQUIRE)) k++;
  if (k < NSTREAM) st[k].used = 2;  // taken, and nobody's yet
  pthread_mutex_unlock(&open_mu);
  if (k == NSTREAM) return w32_crt_errno(c, W32_EMFILE), 1;
  uint32_t access = (o.rd ? 0x80000000u : 0) | (o.wr ? 0x40000000u : 0);
  uint32_t h = w32_file_open(c, name, access, m == 'r' ? 3 : m == 'w' ? 2 : 4);
  stream *s = &st[k];
  if (h == 0xffffffffu) {
    w32_crt_errno(c, last_errno(c));
    __atomic_store_n(&s->used, 0, __ATOMIC_RELEASE);
    return 1;
  }
  pthread_mutex_lock(&s->mu);
  s->h = h;
  s->fd = w32_file_host_fd(h);
  s->text = o.text, s->rd = o.rd, s->wr = o.wr, s->app = o.app;
  s->tty = s->nobuf = s->eof = s->err = s->stop = s->tail = s->given = s->less = s->zed = 0;
  s->state = NONE;
  s->pos = s->len = 0;
  s->cap = BUFSIZE;
  s->twin = 0;
  if (s->text && s->rd && s->wr) {  // a Ctrl-Z at the end of a text file opened to change goes
    uint8_t z = 0;
    off_t end = rc_file_lseek(s->fd, -1, SEEK_END);
    if (end < 0) w32_crt_errno(c, W32_EINVAL);  // (an empty one: errno is left so)
    else if (w32_file_get(c, h, &z, 1) == 1 && z == 0x1a && ftruncate(s->fd, end)) {}
    rc_file_lseek(s->fd, 0, SEEK_SET);
  }
  *g = guest_of(k);
  memset(RC32_H(*g), 0, 32);
  w32_wr32(*g + 16, number_of(s));
  w32_wr32(*g + 24, BUFSIZE);
  __atomic_store_n(&s->used, 1, __ATOMIC_RELEASE);
  flags_out(s);
  unlock(s);
  return 1;
}

// The guest's call: its file name and mode, wide or not; into: where fopen_s puts the FILE. 1 when answered
static int opened(rc_ctx *c, uint32_t name, uint32_t mode, int wide, uint32_t into) {
  char n[2048], m[32];
  if (!name || !mode) return 0;
  const char *path = wide ? w32_wstr(name, n, sizeof n) : w32_crt_s(name);
  const char *how = wide ? w32_wstr(mode, m, sizeof m) : w32_crt_s(mode);
  uint32_t g, e0 = checking ? errno_now(c) : 0;
  if (!open_stream(c, path, how, &g)) return 0;
  if (checking && how[0] == 'r' && !strchr(how, '+')) {
    uint32_t e = errno_now(c), a[3] = {name, mode, 0x40};
    w32_crt_errno(c, (int)e0);
    uint32_t t = crt_call(c, wide ? "_wfsopen" : "_fsopen", a, 3), te = errno_now(c);
    char why[80];
    snprintf(why, sizeof why, "0x%x and errno %u, the CRT's 0x%x and %u", g, e, t, te);
    if (!t != !g || e != te) differs("opening", why, path);
    if (g) lock_of(g)->twin = t, unlock(&st[(g - files) / 32]);
    else if (t) crt_call(c, "fclose", &t, 1);
    w32_crt_errno(c, (int)e);
    counted();
  }
  if (!into) return ret(c, g);
  w32_wr32(into, g);
  return ret(c, g ? 0 : errno_now(c));
}

// --- the exports -----------------------------------------------------------------------------------------
// FILE_FN(id, "export", file, mem, result) { the call; 1 when answered, 0 when the CRT is to answer }. For a check: which
// argument is the FILE (-1: none), what is written ('n' nothing, 'r' as fread, 't' a text, 'p' a position) and which part
// of the result counts ('i' eax, 'q' edx:eax, 'z' whether it is 0, 'v' none)
typedef struct { w32_crt_fn f; int file; char mem, result; } file_fn;
static void both(rc_ctx *c, file_fn *f);
static void translated(rc_ctx *c, file_fn *f) { w32_crt_translated(c, &f->f); }
#define FILE_FN(id, export, file_, mem_, result_)                                                                 \
  static int n_##id(rc_ctx *c);                                                                                   \
  static void x_##id(rc_ctx *c);                                                                                  \
  static file_fn f_##id = {{.name = export, .native = n_##id, .entry = x_##id}, file_, mem_, result_};            \
  static void x_##id(rc_ctx *c) {                                                                                 \
    if (__builtin_expect(checking, 0)) {                                                                          \
      both(c, &f_##id);                                                                                           \
      return;                                                                                                     \
    }                                                                                                             \
    W32_CRT_IN();                                                                                                 \
    if (n_##id(c)) W32_CRT_OUT();                                                                                 \
    else w32_crt_leave(c, &f_##id.f);                                                                             \
  }                                                                                                               \
  static int n_##id(rc_ctx *c)
// the stream of the FILE in argument k, locked, or the CRT's answer
#define STREAM(k) stream *s = lock_of(A(k)); if (!s) return 0
#define RET(v) do { uint32_t v_ = (uint32_t)(v); flags_out(s); unlock(s); return ret(c, v_); } while (0)

// The call made here, and then on the CRT's own stream of the same file: ours stands
static void both(rc_ctx *c, file_fn *f) {
  stream *s = f->file >= 0 ? lock_of(A(f->file)) : 0;
  uint32_t twin = s ? s->twin : 0, esp = (uint32_t)c->r[4], a0 = A(0), a1 = A(1);
  if (s) unlock(s);
  if (!twin) {
    if (!f->f.native(c)) translated(c, f);
    return;
  }
  uint32_t e0 = errno_now(c), file = A(f->file);
  rc_ctx before = *c;
  if (!f->f.native(c)) {  // refused: the CRT says so, once
    translated(c, f);
    return;
  }
  rc_ctx nat = *c;
  uint32_t r = (uint32_t)c->r[0], e = errno_now(c);
  size_t n = f->mem == 'r' ? (size_t)r * a1 : f->mem == 't' && r ? strlen(w32_crt_s(a0)) + 1 : f->mem == 'p' && !r ? 8 : 0;
  uint32_t at = f->mem == 'p' ? a1 : a0;
  void *keep = malloc(n + 1);
  if (keep) memcpy(keep, RC32_H(at), n);
  else n = 0;
  *c = before;
  w32_crt_errno(c, (int)e0);
  w32_wr32(esp + 4 + 4 * (uint32_t)f->file, twin);
  translated(c, f);
  uint32_t t = (uint32_t)c->r[0], high = (uint32_t)c->r[2], te = errno_now(c);
  w32_wr32(esp + 4 + 4 * (uint32_t)f->file, file);
  char why[120] = "";
  if ((f->result == 'z' && !r != !t) || (strchr("iq", f->result) && r != t) || (f->result == 'q' && high != (uint32_t)nat.r[2]))
    snprintf(why, sizeof why, "0x%x, the CRT's 0x%x", r, t);
  else if (e != te) snprintf(why, sizeof why, "errno %u, the CRT's %u", e, te);
  else if (memcmp(keep, RC32_H(at), n)) snprintf(why, sizeof why, "other bytes than the CRT's, of %zu", n);
  if (*why) differs(f->f.name, why, "");
  counted();
  if (n) memcpy(RC32_H(at), keep, n);
  free(keep);
  *c = nat;
  uint64_t regs[3] = {c->r[0], c->r[1], c->r[2]};
  w32_crt_errno(c, (int)e);
  memcpy(c->r, regs, sizeof regs);
}

FILE_FN(fopen, "fopen", -1, 'n', 'v') { return opened(c, A(0), A(1), 0, 0); }
FILE_FN(wfopen, "_wfopen", -1, 'n', 'v') { return opened(c, A(0), A(1), 1, 0); }
static int shares(uint32_t how) { return how == 0x10 || how == 0x20 || how == 0x30 || how == 0x40 || how == 0x80; }  // _SH_
FILE_FN(fsopen, "_fsopen", -1, 'n', 'v') { return shares(A(2)) && opened(c, A(0), A(1), 0, 0); }
FILE_FN(wfsopen, "_wfsopen", -1, 'n', 'v') { return shares(A(2)) && opened(c, A(0), A(1), 1, 0); }
FILE_FN(fopen_s, "fopen_s", -1, 'n', 'v') { return A(0) && opened(c, A(1), A(2), 0, A(0)); }
FILE_FN(wfopen_s, "_wfopen_s", -1, 'n', 'v') { return A(0) && opened(c, A(1), A(2), 1, A(0)); }

FILE_FN(fclose, "fclose", 0, 'n', 'i') {
  STREAM(0);
  if (!s->used) RET(-1);
  int r = flush_out(c, s);
  uint32_t h = s->h;
  free(s->buf);
  s->buf = 0;
  s->state = NONE;
  s->pos = s->len = 0;
  s->rd = s->wr = s->h = s->twin = 0;
  if (h && !w32_file_done(h)) r = -1;
  __atomic_store_n(&s->used, 0, __ATOMIC_RELEASE);
  RET(r);
}

// What the CRT refuses once it has the FILE's lock, which in its own is behind the FILE: behind one made here is the next
// one. So it refuses it for its own standard input
static int refused(rc_ctx *c, int k) {
  stream *s = lock_of(A(k));
  if (s) unlock(s), w32_wr32((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k, iob);
  return 0;
}
FILE_FN(fread, "fread", 3, 'r', 'i') {
  uint32_t p = A(0), size = A(1), n = A(2);
  if (!size || !n) return ret(c, 0);
  uint64_t all = (uint64_t)size * n;
  if (!p || all > 0xffffffffu) return refused(c, 3);
  STREAM(3);
  RET(in_n(c, s, RC32_H(p), (size_t)all) / size);
}
FILE_FN(fwrite, "fwrite", 3, 'n', 'i') {
  uint32_t p = A(0), size = A(1), n = A(2);
  if (!size || !n) return ret(c, 0);
  uint64_t all = (uint64_t)size * n;
  if (!p || all > 0xffffffffu) return refused(c, 3);
  STREAM(3);
  RET(out(c, s, RC32_H(p), (size_t)all) / size);
}
FILE_FN(fgetc, "fgetc", 0, 'n', 'i') { STREAM(0); RET(in(c, s)); }
FILE_FN(fputc, "fputc", 1, 'n', 'i') {
  uint8_t b = (uint8_t)A(0);
  STREAM(1);
  RET(out(c, s, &b, 1) ? b : -1);
}
FILE_FN(ungetc, "ungetc", 1, 'n', 'i') {
  uint8_t b = (uint8_t)A(0);
  STREAM(1);
  RET(A(0) == 0xffffffffu || back(s, &b, 1) ? -1 : b);
}
FILE_FN(fgets, "fgets", 2, 't', 'i') {
  uint32_t p = A(0), n = A(1), k = 0;
  if (!p || (int32_t)n <= 0) return 0;
  STREAM(2);
  uint8_t *t = RC32_H(p);
  while (k < n - 1) {
    if (start_read(c, s) || (s->pos == s->len && fill(c, s))) {
      if (!k) RET(0);
      break;
    }
    uint32_t have = s->len - s->pos, m = have < n - 1 - k ? have : n - 1 - k;
    const uint8_t *from = s->buf + s->pos, *e = memchr(from, '\n', m);
    if (e) m = (uint32_t)(e - from) + 1;
    memcpy(t + k, from, m);
    s->pos += m;
    k += m;
    if (e) break;
  }
  t[k] = 0;
  RET(p);
}
FILE_FN(fputs, "fputs", 1, 'n', 'i') {
  if (!A(0)) return 0;
  const uint8_t *t = RC32_H(A(0));
  size_t n = strlen((const char *)t);
  STREAM(1);
  RET(out(c, s, t, n) == n ? 0 : -1);
}
FILE_FN(puts, "puts", -1, 'n', 'i') {
  if (!A(0)) return 0;
  const uint8_t *t = RC32_H(A(0));
  size_t n = strlen((const char *)t);
  stream *s = lock_of(iob + 32);
  RET(out(c, s, t, n) == n && out(c, s, (const uint8_t *)"\n", 1) ? 0 : -1);
}

// The text is made as _vsnprintf's is: here (win32_crtfmt.c), or by the CRT's own for what that leaves to it
static int print(rc_ctx *c, uint32_t file, uint32_t fmt, uint32_t ap) {
  char small[4096];
  const char *t = small;
  if (!fmt) return 0;
  stream *s = lock_of(file);
  if (!s) return 0;
  uint32_t g = 0;
  int n = w32_crt_format(small, sizeof small, fmt, ap);
  if (n < 0) {
    n = (int)crt_call(c, "_vscprintf", (uint32_t[]){fmt, ap}, 2);
    if (n > 0) {
      if ((g = w32_heap_get((uint32_t)n + 1, 0))) crt_call(c, "_vsnprintf", (uint32_t[]){g, (uint32_t)n + 1, fmt, ap}, 4);
      else n = -1;
      t = g ? w32_crt_s(g) : small;
    }
  }
  if (n > 0 && out(c, s, (const uint8_t *)t, (size_t)n) != (size_t)n) n = -1;
  if (n > 0 && s->nobuf && s->rd) s->state = WRITING;  // (written a character at a time)
  if (g) w32_heap_free(g);
  RET(n);
}
FILE_FN(fprintf, "fprintf", 0, 'n', 'i') { return print(c, A(0), A(1), (uint32_t)c->r[4] + 12); }
FILE_FN(vfprintf, "vfprintf", 0, 'n', 'i') { return print(c, A(0), A(1), A(2)); }
FILE_FN(printf, "printf", -1, 'n', 'i') { return print(c, iob + 32, A(0), (uint32_t)c->r[4] + 8); }

FILE_FN(fseek, "fseek", 0, 'n', 'i') {
  uint32_t to = A(1), whence = A(2);
  if (whence > 2) return 0;
  STREAM(0);
  if (whence == 1) to += (uint32_t)tell32(c, s), whence = 0;  // (so not past 2 GB)
  RET(seek(c, s, (int32_t)to, whence, 0));
}
FILE_FN(fseeki64, "_fseeki64", 0, 'n', 'i') {
  if (A(3) > 2) return 0;
  STREAM(0);
  RET(seek(c, s, (int64_t)((uint64_t)A(2) << 32 | A(1)), A(3), 0));
}
FILE_FN(rewind, "rewind", 0, 'n', 'v') {
  STREAM(0);
  seek(c, s, 0, 0, 1);
  s->err = 0;
  RET(c->r[0]);
}
FILE_FN(ftell, "ftell", 0, 'n', 'i') {
  STREAM(0);
  RET(tell32(c, s));
}
FILE_FN(ftelli64, "_ftelli64", 0, 'n', 'q') {
  STREAM(0);
  int64_t at = tell(c, s);
  c->r[2] = (uint32_t)((uint64_t)at >> 32);
  RET(at);
}
FILE_FN(fgetpos, "fgetpos", 0, 'p', 'i') {
  if (!A(1)) return 0;
  STREAM(0);
  int64_t at = tell(c, s);
  w32_wr64(A(1), (uint64_t)at);
  RET(at == -1 ? -1 : 0);
}
FILE_FN(fsetpos, "fsetpos", 0, 'n', 'i') {
  if (!A(1)) return 0;
  STREAM(0);
  int64_t at;
  memcpy(&at, RC32_H(A(1)), 8);
  RET(seek(c, s, at, 0, 0));
}
FILE_FN(feof, "feof", 0, 'n', 'z') { STREAM(0); RET(s->used && s->eof ? 0x10 : 0); }
FILE_FN(ferror, "ferror", 0, 'n', 'z') { STREAM(0); RET(s->used && s->err ? 0x20 : 0); }

// Every stream that waits to write. The process's end asks with other threads still in the middle of a call: theirs is
// left then
static int flush_all(rc_ctx *c, int wait) {
  int r = 0;
  for (int k = 0; k < NSTREAM; k++) {
    stream *s = &st[k];
    if (__atomic_load_n(&s->used, __ATOMIC_ACQUIRE) != 1 || (wait ? pthread_mutex_lock(&s->mu) : pthread_mutex_trylock(&s->mu))) continue;
    if (s->used == 1 && s->state == WRITING && flush_out(c, s)) r = -1;
    flags_out(s);
    unlock(s);
  }
  return r;
}
void w32_crtfile_flush(void) {
  if (files) flush_all(rc32_thread_ctx(), 0);
}
FILE_FN(fflush, "fflush", 0, 'n', 'i') {
  if (!A(0)) {  // and the CRT's own
    int r = flush_all(c, 1);
    return ret(c, crt_call(c, "fflush", (uint32_t[]){0}, 1) | (uint32_t)r);
  }
  STREAM(0);
  RET(s->used ? flush1(c, s) : 0);
}
FILE_FN(setvbuf, "setvbuf", 0, 'n', 'i') {  // (the buffer is always ours: what a caller's holds isn't said)
  uint32_t how = A(2), size = A(3);
  if ((how != 4 && how != 0 && how != 0x40) || (how != 4 && (size < 2 || size > 0x7fffffff))) return 0;
  STREAM(0);
  flush1(c, s);
  s->eof = 0;
  s->nobuf = how == 4;
  s->given = 1;
  s->zed = 0;
  s->less = 0;
  s->cap = how == 4 ? 2 : size & ~1u;
  free(s->buf);
  s->buf = 0;
  if (room(s)) RET(-1);
  w32_wr32(A(0) + 24, s->cap);
  RET(0);
}
// The lock is the stream's own, so a thread that holds it may go on to use the stream
FILE_FN(lock_file, "_lock_file", 0, 'n', 'v') { STREAM(0); (void)s; return ret(c, (uint32_t)c->r[0]); }
FILE_FN(unlock_file, "_unlock_file", 0, 'n', 'v') {
  STREAM(0);
  unlock(s);  // this one's
  RET(c->r[0]);  // and _lock_file's
}

// Wide characters, for msvcp100's wide file buffer: a byte each in text, two in binary ("C" locale)
FILE_FN(fgetwc, "fgetwc", 0, 'n', 'i') {
  STREAM(0);
  int a = in(c, s), b = a < 0 || s->text ? 0 : in(c, s);
  RET(a < 0 || b < 0 ? 0xffff : a | b << 8);
}
FILE_FN(fputwc, "fputwc", 1, 'n', 'i') {
  uint32_t w = A(0) & 0xffff;
  uint8_t b[2] = {(uint8_t)w, (uint8_t)(w >> 8)};
  STREAM(1);
  size_t n = s->text ? 1 : 2;
  if (s->text && w > 255) {
    w32_crt_errno(c, W32_EILSEQ);
    RET(0xffff);
  }
  RET(out(c, s, b, n) == n ? w : 0xffff);
}
FILE_FN(ungetwc, "ungetwc", 1, 'n', 'i') {
  uint32_t w = A(0) & 0xffff;
  uint8_t b[2] = {(uint8_t)w, (uint8_t)(w >> 8)};
  STREAM(1);
  RET(w == 0xffff || (s->text && w > 255) || back(s, b, s->text ? 1 : 2) ? 0xffff : w);
}

// --- file numbers -----------------------------------------------------------------------------------------
FILE_FN(iob_func, "__iob_func", -1, 'n', 'i') { return ret(c, iob); }
FILE_FN(fileno, "_fileno", 0, 'n', 'v') {
  STREAM(0);
  uint32_t n = number_of(s);
  if (n < 3) return unlock(s), 0;  // the CRT knows if there is such a file
  RET(s->used ? n : -1);
}
FILE_FN(setmode, "_setmode", -1, 'n', 'v') {
  uint32_t m = A(1);
  if (A(0) < FILE_NUMBERS && (A(0) > 2 || (m != 0x4000 && m != 0x8000))) return 0;
  stream *s = lock_number(A(0));
  if (!s) return 0;
  if (!s->used || (m != 0x4000 && m != 0x8000)) {  // (the wide modes aren't here: the game sets none)
    w32_crt_errno(c, s->used ? W32_EINVAL : W32_EBADF);
    RET(-1);
  }
  int was = s->text ? 0x4000 : 0x8000;
  s->text = m == 0x4000;
  if (s->twin) crt_call(c, "_setmode", (uint32_t[]){crt_call(c, "_fileno", &s->twin, 1), m}, 2);
  if (number_of(s) < 3) return unlock(s), 0;  // and the CRT's own
  RET(was);
}

// --- files and folders by name, and what a file is --------------------------------------------------------
#ifdef __linux__  // no time of birth in its stat: as win32_kfile.c has it
#define ST_CREATED(st) ((st)->st_mtime)
#else
#define ST_CREATED(st) ((st)->st_birthtime)
#endif
static uint32_t mode_bits(const struct stat *x) {
  return (S_ISDIR(x->st_mode) ? 040111 : 0100000) | (x->st_mode & S_IWUSR ? 0666 : 0444);
}
// _stat64i32 (48 bytes) or _stat64 (56), the size as wide as the name says
static void put_stat(uint32_t b, const struct stat *x, uint32_t dev, uint32_t mode, int64_t size, int wide) {
  int64_t t[3] = {x->st_atime, x->st_mtime, ST_CREATED(x)};
  uint16_t m = (uint16_t)mode, links = 1;
  uint8_t *o = memset(RC32_H(b), 0, 14);  // (the gaps are left as they were)
  memcpy(o, &dev, 4);
  memcpy(o + 6, &m, 2);
  memcpy(o + 8, &links, 2);
  memcpy(o + 16, &dev, 4);
  memcpy(o + (wide ? 24 : 20), &size, wide ? 8 : 4);
  memcpy(o + (wide ? 32 : 24), t, 24);
}
FILE_FN(fstat, "_fstat64i32", -1, 'n', 'v') {
  if (!A(1) || A(0) < FILE_NUMBERS) return 0;
  stream *s = lock_number(A(0));
  if (!s) return 0;
  struct stat x;
  if (!s->used || rc_file_fstat(s->fd, &x) || !S_ISREG(x.st_mode)) {
    w32_crt_errno(c, W32_EBADF);
    RET(-1);
  }
  memset(RC32_H(A(1)), 0, 48);
  put_stat(A(1), &x, 0, mode_bits(&x), x.st_size, 0);
  RET(0);
}

static int look(rc_ctx *c, const char *name, uint32_t b, int wide) {
  struct stat x;
  char drive = 'C';
  int root = 0;
  if (strpbrk(name, "?*") || (name[0] && name[1] == ':' && !name[2]) || !w32_file_look(c, name, &x, &drive, &root)) {
    w32_crt_errno(c, W32_ENOENT);
    return w32_crt_i(c, (uint32_t)-1);
  }
  if (!wide && x.st_size > 0xffffffffll) return w32_crt_i(c, (uint32_t)-1);  // (and no errno)
  if (root) {  // a drive has no date and no size of its own: the first of 1980, as the clock on the wall had it
    struct tm t = {.tm_year = 80, .tm_mday = 1, .tm_isdst = -1};
    x.st_atime = x.st_mtime = mktime(&t);
#ifndef __linux__
    x.st_birthtime = x.st_mtime;
#endif
    x.st_size = 0;
  }
  uint32_t mode = mode_bits(&x);
  const char *dot = strrchr(name, '.');
  if (dot && (!strcasecmp(dot, ".exe") || !strcasecmp(dot, ".cmd") || !strcasecmp(dot, ".bat") || !strcasecmp(dot, ".com")))
    mode |= 0111;
  put_stat(b, &x, (uint32_t)(drive - 'A'), mode, x.st_size, wide);
  return w32_crt_i(c, 0);
}
// These change nothing, so a check makes them twice as win32_crt.c makes its own
#define ASK_FN(id, writes)                                                                \
  static int q_##id(rc_ctx *c);                                                           \
  static void x_##id(rc_ctx *c);                                                          \
  static w32_crt_fn f_##id = {#id, q_##id, writes, 'i', x_##id, 0, 0, 0};                 \
  static void x_##id(rc_ctx *c) { ask(c, &f_##id); }                                      \
  static int q_##id(rc_ctx *c)
static void ask(rc_ctx *c, w32_crt_fn *f) {
  if (checking) {
    char why[200] = "";
    uint32_t name = A(0);
    if (!w32_crt_compare(c, f, why, sizeof why)) differs(f->name, why, *f->name == '_' && f->name[1] == 's' ? w32_crt_s(name) : "");
    counted();
    return;
  }
  W32_CRT_IN();
  if (!f->native(c)) {
    w32_crt_leave(c, f);
    return;
  }
  W32_CRT_OUT();
  w32_crt_ret(c);
}
static int area(w32_crt_area *a, uint32_t at, uint32_t n) { return a[0].at = at, a[0].n = at ? n : 0, at != 0; }
static int w_48(rc_ctx *c, w32_crt_area *a) { return area(a, A(1), 48); }
static int w_56(rc_ctx *c, w32_crt_area *a) { return area(a, A(1), 56); }
static int w_cwd(rc_ctx *c, w32_crt_area *a) { return (int32_t)A(1) > 0 && area(a, A(0), A(1) < 1024 ? A(1) : 1024); }
ASK_FN(_stat64i32, w_48) { return A(0) && A(1) && look(c, w32_crt_s(A(0)), A(1), 0); }
ASK_FN(_stat64, w_56) { return A(0) && A(1) && look(c, w32_crt_s(A(0)), A(1), 1); }
ASK_FN(_wstat64, w_56) {
  char n[2048];
  return A(0) && A(1) && look(c, w32_wstr(A(0), n, sizeof n), A(1), 1);
}
ASK_FN(_getcwd, w_cwd) {
  char d[1024];
  if (!A(0) || (int32_t)A(1) <= 0) return 0;  // (with no buffer it makes one)
  w32_cwd(d, sizeof d);
  size_t n = strlen(d);
  if (n >= A(1)) {
    *w32_crt_s(A(0)) = 0;
    w32_crt_errno(c, W32_ERANGE);
    return w32_crt_i(c, 0);
  }
  memcpy(RC32_H(A(0)), d, n + 1);
  return w32_crt_i(c, A(0));
}

static int did(rc_ctx *c, int ok) {
  if (!ok) w32_crt_errno(c, last_errno(c));
  return ret(c, ok ? 0 : 0xffffffffu);
}
FILE_FN(remove, "remove", -1, 'n', 'i') { return A(0) && did(c, w32_file_delete(c, w32_crt_s(A(0)))); }
FILE_FN(mkdir, "_mkdir", -1, 'n', 'i') { return A(0) && did(c, w32_dir_make(c, w32_crt_s(A(0)))); }
FILE_FN(rename, "rename", -1, 'n', 'i') {
  return A(0) && A(1) && did(c, w32_file_move(c, w32_crt_s(A(0)), w32_crt_s(A(1))));
}

// --- registration ----------------------------------------------------------------------------------------
static file_fn *const by_stream[] = {
    &f_fopen, &f_wfopen, &f_fsopen, &f_wfsopen, &f_fopen_s, &f_wfopen_s, &f_fclose, &f_fread, &f_fwrite, &f_fgetc, &f_fputc,
    &f_ungetc, &f_fgets, &f_fputs, &f_puts, &f_fprintf, &f_vfprintf, &f_printf, &f_fseek, &f_fseeki64, &f_rewind, &f_ftell,
    &f_ftelli64, &f_fgetpos, &f_fsetpos, &f_feof, &f_ferror, &f_fflush, &f_setvbuf, &f_lock_file, &f_unlock_file, &f_fgetwc,
    &f_fputwc, &f_ungetwc, &f_iob_func, &f_fileno, &f_setmode, &f_fstat, &f_remove, &f_mkdir, &f_rename};
static w32_crt_fn *const by_name[] = {&f__stat64i32, &f__stat64, &f__wstat64, &f__getcwd};

int w32_crtfile_register(const rc32_module *msvcr100) {
  const char *e = getenv("LP_NATIVE_FILES");
#ifdef __APPLE__
  int on = e && *e && *e != '0';
#else
  int on = !e || *e != '0';
#endif
  if (!on) {
    fprintf(stderr, "lp: msvcr100's files run translated (LP_NATIVE_FILES)\n");
    return 0;
  }
  iob = rc32_image_export(rc32_image_base("msvcr100.dll"), "_iob");
  if (!iob || !(files = rc32_alloc(32 * NSTREAM))) {
    fprintf(stderr, "lp: msvcr100 has no _iob: its files run translated\n");
    return 0;
  }
  w32_crt_watch(msvcr100);
  checking = e && !strcmp(e, "check");
  if (checking) fprintf(stderr, "lp: LP_NATIVE_FILES=check: each file read is read by the translated msvcr100 as well\n");
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  for (int k = 0; k < NSTREAM; k++) pthread_mutex_init(&st[k].mu, &a);
  for (int k = 0; k < 3; k++) {  // the console's, which is a device: written at each call
    stream *s = &st[k];
    s->fd = k;
    s->text = s->tty = s->used = 1;
    s->rd = !k;
    s->wr = !!k;
    s->cap = BUFSIZE;
  }
  int n = 0;
  for (size_t k = 0; k < sizeof by_stream / sizeof by_stream[0]; k++)
    n += !rc32_override_add("msvcr100.dll", by_stream[k]->f.name, by_stream[k]->f.entry);
  for (size_t k = 0; k < sizeof by_name / sizeof by_name[0]; k++)
    n += !rc32_override_add("msvcr100.dll", by_name[k]->name, by_name[k]->entry);
  return n;
}

// --- what these leave to the pair, for our own (win32_crtown.c) -----------------------------------------------------------
#define BACK w32_own_back
#define EOF_ 0xffffffffu
// A FILE that is none, or no text: refused. (Every FILE of our own pair was made here)
W32_LEFT_REFUSES(fclose, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(fread, W32_EINVAL, 0)
W32_LEFT_REFUSES(fwrite, W32_EINVAL, 0)
W32_LEFT_REFUSES(fgetc, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(fputc, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(ungetc, W32_EINVAL, EOF_)
W32_LEFT(fgets) { BACK(c, A(0) && !A(1) ? 0 : w32_own_refuse(c, "fgets", W32_EINVAL, 0)); }  // (into no room at all: nothing)
W32_LEFT_REFUSES(fputs, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(puts, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(printf, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(fprintf, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(vfprintf, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(fseek, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(_fseeki64, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(rewind, W32_EINVAL, 0)
W32_LEFT_REFUSES(ftell, W32_EINVAL, EOF_)
W32_LEFT(_ftelli64) { c->r[2] = EOF_, BACK(c, w32_own_refuse(c, "_ftelli64", W32_EINVAL, EOF_)); }
W32_LEFT_REFUSES(fgetpos, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(fsetpos, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(feof, W32_EINVAL, 0)
W32_LEFT_REFUSES(ferror, W32_EINVAL, 0)
W32_LEFT(fflush) { BACK(c, A(0) ? w32_own_refuse(c, "fflush", W32_EINVAL, EOF_) : 0); }  // (all of them: there are no more)
W32_LEFT_REFUSES(setvbuf, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(_lock_file, W32_EINVAL, 0)
W32_LEFT_REFUSES(_unlock_file, W32_EINVAL, 0)
W32_LEFT_REFUSES(fgetwc, W32_EINVAL, 0xffff)
W32_LEFT_REFUSES(fputwc, W32_EINVAL, 0xffff)
W32_LEFT_REFUSES(ungetwc, W32_EINVAL, 0xffff)

// Opening with a mode that mode_of() doesn't take: blanks in it mean nothing, nor does T (a file that is soon gone); the
// second of a kind ends it, and N, for other processes, does nothing. Any other letter, an encoding (ccs=) and a file that
// goes as it is closed (D) are refused: the last two are in Microsoft's, and the game has neither
static int plain_mode(const char *m, char *o, size_t n) {
  size_t k = 0;
  int seen = 0;
  while (*m == ' ') m++;
  if (*m != 'r' && *m != 'w' && *m != 'a') return 0;
  o[k++] = *m++;
  for (; *m && k < n - 1; m++) {
    static const char kinds[] = "+bcSTtnR";  // (four pairs, + and T without one)
    const char *p = strchr(kinds, *m);
    if (*m == ' ' || *m == 'N') continue;
    if (!p) return 0;
    int of = *m == '+' ? 1 : *m == 'T' ? 2 : *m == 'b' || *m == 't' ? 4 : *m == 'c' || *m == 'n' ? 8 : 16;
    if (seen & of) break;
    seen |= of;
    if (*m != 'T') o[k++] = *m;
  }
  o[k] = 0;
  return 1;
}
static void opens(rc_ctx *c, const char *name, uint32_t file, uint32_t mode, int wide, int good, uint32_t into, int is_s) {
  char n[2048], m[64], how[64];
  uint32_t g = 0;
  good &= file && mode && (!is_s || into);
  if (good) {
    const char *path = wide ? w32_wstr(file, n, sizeof n) : w32_crt_s(file);
    const char *given = wide ? w32_wstr(mode, how, sizeof how) : w32_crt_s(mode);
    if (!*path) w32_crt_errno(c, W32_EINVAL);
    else good = plain_mode(given, m, sizeof m) && open_stream(c, path, m, &g);
  }
  if (into) w32_wr32(into, g);
  if (!good) w32_own_refuse(c, name, W32_EINVAL, 0);
  BACK(c, !is_s ? g : !good ? W32_EINVAL : g ? 0 : errno_now(c));
}
W32_LEFT(fopen) { opens(c, "fopen", A(0), A(1), 0, 1, 0, 0); }
W32_LEFT(_wfopen) { opens(c, "_wfopen", A(0), A(1), 1, 1, 0, 0); }
W32_LEFT(_fsopen) { opens(c, "_fsopen", A(0), A(1), 0, shares(A(2)), 0, 0); }
W32_LEFT(_wfsopen) { opens(c, "_wfsopen", A(0), A(1), 1, shares(A(2)), 0, 0); }
W32_LEFT(fopen_s) { opens(c, "fopen_s", A(1), A(2), 0, 1, A(0), 1); }
W32_LEFT(_wfopen_s) { opens(c, "_wfopen_s", A(1), A(2), 1, 1, A(0), 1); }

// The numbers of the standard files, which are the console's: the native functions ask here once they have done their part
static int std_binary[3];
W32_LEFT(_fileno) {
  uint32_t k = (A(0) - iob) / 32;
  if (A(0) - iob >= 96) BACK(c, w32_own_refuse(c, "_fileno", W32_EINVAL, EOF_));
  else BACK(c, st[k].used ? k : EOF_);
}
W32_LEFT(_setmode) {
  uint32_t k = A(0), m = A(1);
  if (m != 0x4000 && m != 0x8000) BACK(c, w32_own_refuse(c, "_setmode", W32_EINVAL, EOF_));
  else if (k > 2) BACK(c, w32_own_refuse(c, "_setmode", W32_EBADF, EOF_));
  else BACK(c, __atomic_exchange_n(&std_binary[k], m == 0x8000, __ATOMIC_ACQ_REL) ? 0x8000 : 0x4000);
}
W32_LEFT(_fstat64i32) {
  uint32_t k = A(0), to = A(1);
  if (!to) return BACK(c, w32_own_refuse(c, "_fstat64i32", W32_EINVAL, EOF_));
  memset(RC32_H(to), 0, 48);
  if (k > 2) return BACK(c, w32_own_refuse(c, "_fstat64i32", W32_EBADF, EOF_));
  uint16_t mode = 020000, links = 1;  // a device
  w32_wr32(to, k), w32_wr32(to + 16, k);
  memcpy(RC32_H(to + 6), &mode, 2), memcpy(RC32_H(to + 8), &links, 2);
  BACK(c, 0);
}
W32_LEFT_REFUSES(_stat64i32, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(_stat64, W32_EINVAL, EOF_)
W32_LEFT_REFUSES(_wstat64, W32_EINVAL, EOF_)
W32_LEFT(_getcwd) {  // with no buffer: one of the heap, of the size given or as large as it must be
  char d[1024];
  if (A(0)) return BACK(c, w32_own_refuse(c, "_getcwd", W32_EINVAL, 0));
  w32_cwd(d, sizeof d);
  uint32_t n = (uint32_t)strlen(d) + 1, g = w32_heap_get((int32_t)A(1) > (int32_t)n ? A(1) : n, 0);
  if (g) memcpy(RC32_H(g), d, n);
  else w32_crt_errno(c, 12);
  BACK(c, g);
}
// no name: no such file
W32_LEFT(remove) { w32_crt_errno(c, W32_ENOENT), BACK(c, EOF_); }
W32_LEFT(_mkdir) { w32_crt_errno(c, W32_ENOENT), BACK(c, EOF_); }
W32_LEFT(rename) { w32_crt_errno(c, W32_EINVAL), BACK(c, EOF_); }

#define ROW W32_LEFT_ROW
const w32_own_row w32_own_file[] = {
    ROW(fclose) ROW(fread) ROW(fwrite) ROW(fgetc) ROW(fputc) ROW(ungetc) ROW(fgets) ROW(fputs) ROW(puts) ROW(printf) ROW(fprintf)
    ROW(vfprintf) ROW(fseek) ROW(_fseeki64) ROW(rewind) ROW(ftell) ROW(_ftelli64) ROW(fgetpos) ROW(fsetpos) ROW(feof) ROW(ferror)
    ROW(fflush) ROW(setvbuf) ROW(_lock_file) ROW(_unlock_file) ROW(fgetwc) ROW(fputwc) ROW(ungetwc) ROW(fopen) ROW(_wfopen)
    ROW(_fsopen) ROW(_wfsopen) ROW(fopen_s) ROW(_wfopen_s) ROW(_fileno) ROW(_setmode) ROW(_fstat64i32) ROW(_stat64i32)
    ROW(_stat64) ROW(_wstat64) ROW(_getcwd) ROW(remove) ROW(_mkdir) ROW(rename) {0, 0, 0}};
#undef ROW
