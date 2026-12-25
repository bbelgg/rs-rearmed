// pair_probe's part for msvcr100's native files (win-x86/shims/win32_crtfile.c) against the translated exports they
// stand in for: the same made-up calls on two copies of a file, one by each side, with the result, errno, what was
// read, the position and at the end the file on the disk compared. A stream belongs to the side that opened it, so both
// sides are asked in their own, and one of the CRT's own is handed to the native functions as well, which have to pass
// it on. -bench: the time of the things the game does with its files, by both.
//
// Wine's pair differs from Microsoft's in a few things (win-x86/crt/wine/README.md), and the native functions follow
// Microsoft's. What differs that way isn't asked of Wine's: `wine` below.
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "rc32.h"
#include "win32_shims.h"

int crt_file_probe(rc_ctx *c, int verbose, int bench);
rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c

#define SENT 0xfffffff0u  // the return address the calls below push
#define ROOM 20000

enum {
  OPEN, SOPEN, OPENS, WOPENS, WSOPEN, CLOSE, READ, WRITE, GETC, PUTC, UNGETC, GETS, PUTS, PRINTF, VPRINTF, SEEK, SEEK64, TELL, TELL64,
  REWIND, ISEOF, ISERR, FLUSH, FILENO, FSTAT, SETVBUF, GETPOS, SETPOS, SETMODE, LOCK, UNLOCK, GETWC, PUTWC, UNGETWC, STAT, STAT32,
  WSTAT, CWD, NF
};
static const struct { const char *name; int args; } fns[NF] = {
    {"fopen", 2}, {"_fsopen", 3}, {"fopen_s", 3}, {"_wfopen_s", 3}, {"_wfsopen", 3}, {"fclose", 1}, {"fread", 4}, {"fwrite", 4},
    {"fgetc", 1}, {"fputc", 2}, {"ungetc", 2}, {"fgets", 3}, {"fputs", 2}, {"fprintf", 6}, {"vfprintf", 3}, {"fseek", 3},
    {"_fseeki64", 4}, {"ftell", 1}, {"_ftelli64", 1}, {"rewind", 1}, {"feof", 1}, {"ferror", 1}, {"fflush", 1}, {"_fileno", 1},
    {"_fstat64i32", 2}, {"setvbuf", 4}, {"fgetpos", 2}, {"fsetpos", 2}, {"_setmode", 2}, {"_lock_file", 1}, {"_unlock_file", 1},
    {"fgetwc", 1}, {"fputwc", 2}, {"ungetwc", 2}, {"_stat64", 2}, {"_stat64i32", 2}, {"_wstat64", 2}, {"_getcwd", 2}};
static rc_fn side[2][NF];  // 0 translated, 1 native; 0 where Wine's list hasn't the name
static int wine;
static __thread uint32_t err_at;
static rc_fn f_errno;

static long fails, calls;
#define FAIL(...) \
  do { \
    if (__atomic_fetch_add(&fails, 1, __ATOMIC_RELAXED) < 30) fprintf(stderr, "FAIL files: " __VA_ARGS__), fputc('\n', stderr); \
  } while (0)

static uint32_t run(rc_ctx *c, rc_fn f, int n, const uint32_t *a) {
  uint32_t esp = (uint32_t)c->r[4], sp = esp;
  uint64_t keep[4] = {c->r[3] = 0xb0b0b0b0u, c->r[5] = 0xb5b5b5b5u, c->r[6] = 0xb6b6b6b6u, c->r[7] = 0xb7b7b7b7u};
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, SENT);
  c->r[4] = sp;
  f(c);
  if (c->ret_to != SENT || (uint32_t)c->r[4] != sp + 4) FAIL("returned to 0x%x, esp off by %d", c->ret_to, (int)((uint32_t)c->r[4] - sp - 4));
  if (c->r[3] != keep[0] || c->r[5] != keep[1] || c->r[6] != keep[2] || c->r[7] != keep[3]) FAIL("ebx, ebp, esi or edi changed");
  c->r[4] = esp;
  return (uint32_t)c->r[0];
}
#define DO(s, k, ...) run(c, side[s][k], fns[k].args, (uint32_t[8]){__VA_ARGS__})

static uint32_t rnd(uint32_t *s) {
  *s ^= *s << 13, *s ^= *s >> 17, *s ^= *s << 5;
  return *s;
}
static uint32_t text(const char *s) {  // eight at a time a thread
  static __thread uint32_t b[8], k;
  if (!b[k & 7]) b[k & 7] = w32_heap_alloc(4096);
  uint32_t g = b[k++ & 7];
  strcpy(RC32_H(g), s);
  return g;
}
static uint32_t wide(const char *s) {
  uint32_t g = text("");
  w32_put_wstr(g, 1000, s);
  return g;
}

// What a file has to begin with: anything (0), lines that end in CR LF (1), and with LF or CR alone as well (2), and
// with a Ctrl-Z in some (3)
static void make(const char *win, uint32_t s, int kind, int n) {
  char p[4096];
  FILE *f = fopen(w32_path(win, p, sizeof p), "wb");
  if (!f) {
    FAIL("can't make %s", p);
    return;
  }
  for (int k = 0; k < n; k++) {
    uint32_t r = rnd(&s) % 100;
    if (kind && r < 6) fputs("\r\n", f);
    else if (kind > 1 && r < 9) fputc('\n', f);
    else if (kind > 1 && r < 11) fputc('\r', f);
    else if (kind > 2 && r < 12 && rnd(&s) % 30 == 0) fputc(0x1a, f);
    else fputc(kind ? 32 + rnd(&s) % 90 : rnd(&s) & 255, f);
  }
  fclose(f);
  utimensat(AT_FDCWD, p, (struct timespec[2]){{1000000000}, {1200000000}}, 0);
}
static char *whole(const char *win, long *n) {
  char p[4096];
  FILE *f = fopen(w32_path(win, p, sizeof p), "rb");
  *n = -1;
  if (!f) return 0;
  fseek(f, 0, SEEK_END), *n = ftell(f), rewind(f);
  char *d = malloc((size_t)*n + 1);
  if (fread(d, 1, (size_t)*n, f) != (size_t)*n) *n = -2;
  fclose(f);
  return d;
}

static const char *const modes[] = {"r", "rb", "r+", "r+b", "w", "wb", "w+", "w+b", "a", "ab", "a+", "a+b", "rt", "wtc", "rbS", "rn"};
static const uint32_t sizes[] = {1, 2, 3, 10, 100, 4000, 4096, 5000, 9000};
static long rounds = 2500, shown = -1;  // FILE_ROUNDS; FILE_ONE: the file whose calls are said, each
typedef struct { uint32_t buf[2], pos[2], f[2]; char name[2][64]; uint32_t seed; } place;

static uint32_t open_by(rc_ctx *c, int w, uint32_t how, const char *name, const char *mode, uint32_t to) {
  w32_wr32(to, 0);
  uint32_t r = 0;
  switch (how) {
    case 0: return DO(w, OPEN, text(name), text(mode));
    case 1: return DO(w, SOPEN, text(name), text(mode), 0x20);
    case 2: r = DO(w, OPENS, to, text(name), text(mode)); break;
    case 3: r = DO(w, WOPENS, to, wide(name), wide(mode)); break;
    case 4: return DO(w, WSOPEN, wide(name), wide(mode), 0x40);
  }
  if (!r != !!w32_rd32(to)) FAIL("fopen_s says %u, and the FILE is 0x%x", r, w32_rd32(to));
  return w32_rd32(to);
}

// One file opened by each side, some calls on it, and closed
static void one(rc_ctx *c, place *p, long t) {
  uint32_t s = p->seed * 2654435761u ^ (uint32_t)(t + 1) * 7919, cs, how, e[2];
  for (int k = 0; k < 5; k++) rnd(&s);
  const char *mode = modes[rnd(&s) % 16];
  static const int len[8] = {0, 1, 100, 4095, 4096, 4097, 9000, 20000};
  int kind = (int)(rnd(&s) % 4), size = len[rnd(&s) % 8], is_text = !strchr(mode, 'b');
  if (wine && is_text && kind != 1) kind = 1;  // (ftell in the others, where the two pairs are off in their own ways)
  int w16 = rnd(&s) % 5 == 0;  // read and written in wide characters alone, from even places, as msvcp100's file buffer does
  if (w16) size &= ~1;
  int rd = strchr(mode, 'r') || strchr(mode, '+'), wr = !strchr(mode, 'r') || strchr(mode, '+'), both = rd && wr;
  cs = rnd(&s) | 1, how = rnd(&s) % 5;
  int exists = rnd(&s) % 8 != 0;
  char path[4096], what[200] = "";
  for (int w = 0; w < 2; w++) {
    unlink(w32_path(p->name[w], path, sizeof path));
    if (exists) make(p->name[w], cs, kind, size);
  }
  uint32_t *f = p->f;
  for (int w = 0; w < 2; w++) {
    w32_wr32(err_at, 99);
    f[w] = open_by(c, w, how, p->name[w], mode, p->pos[0]);
    e[w] = w32_rd32(err_at);
    if (wine && f[w] && is_text && both) e[w] = 99;
  }
  if (!f[0] != !f[1] || e[0] != e[1])
    FAIL("open %ld \"%s\", a file there %d of %d: 0x%x and errno %u, the CRT's 0x%x and %u", t, mode, exists, size, f[1], e[1], f[0], e[0]);
  if (!f[0] || !f[1]) {
    for (int w = 0; w < 2; w++)
      if (f[w]) DO(w, CLOSE, f[w]);
    return;
  }
  int unbuffered = 0;
  if (rnd(&s) % 10 == 0 && !wine) {
    uint32_t m = rnd(&s) % 2 ? 4 : 0, n = 2 + rnd(&s) % 6000;
    unbuffered = m == 4;
    for (int w = 0; w < 2; w++) DO(w, SETVBUF, f[w], 0, m, n);
    if (t == shown) fprintf(stderr, "  %u: setvbuf %u, %u\n", p->seed, m, n);
  }
  int state = 0, n_ops = (int)(rnd(&s) % 60), bad = 0;  // 1 reading, 2 writing
  for (int o = 0; o <= n_ops && !bad; o++) {
    static const int kinds[32] = {READ, READ, READ, GETC, GETC, GETS, GETS, WRITE, WRITE, PUTC, PUTS, PRINTF, VPRINTF, SEEK, SEEK,
                                  SEEK64, TELL, TELL64, ISEOF, ISERR, FLUSH, FSTAT, REWIND, GETPOS, SETPOS, UNGETC, GETWC, PUTWC,
                                  UNGETWC, SETMODE, LOCK, GETC};
    int q = o == n_ops ? TELL : kinds[rnd(&s) % 32];
    int reads = q == READ || q == GETC || q == GETS || q == UNGETC || q == GETWC || q == UNGETWC;
    int writes = q == WRITE || q == PUTC || q == PUTS || q == PRINTF || q == VPRINTF || q == PUTWC;
    // what C allows alone: the rest is asked by misuse() below
    if ((reads && (!rd || state == 2)) || (writes && (!wr || state == 1)) || (q == FLUSH && state == 1)) continue;
    if ((q == UNGETC || q == UNGETWC) && state != 1) continue;
    if (w16 ? (reads || writes || q == SETMODE) && q != GETWC && q != PUTWC && q != UNGETWC : q == GETWC || q == PUTWC || q == UNGETWC) continue;
    if (!side[0][q] || (q == SETMODE && (state || wine)) || (wine && (q == UNGETWC || (is_text && q == UNGETC)))) continue;
    if (reads) state = 1;
    if (writes) state = 2;
    if (both && (q == SEEK || q == SEEK64 || q == REWIND || q == FLUSH || q == SETPOS)) state = 0;
    uint32_t r[2], h[2] = {0, 0}, x = rnd(&s), y = rnd(&s), n = 0;
    for (int w = 0; w < 2; w++) {
      uint32_t b = p->buf[w];
      w32_wr32(err_at, 99);
      memset(RC32_H(b), 0x55, ROOM);
      switch (q) {
        case READ: {
          uint32_t a = 1 + x % 8, m = sizes[y % 9] / a + 1;
          r[w] = DO(w, READ, b, a, m, f[w]);
          n = r[w] * a;
          snprintf(what, sizeof what, "fread %u x %u", a, m);
          break;
        }
        case GETS:
          n = wine ? sizes[1 + x % 5] : sizes[x % 6];
          r[w] = DO(w, GETS, b, n, f[w]) == b;
          snprintf(what, sizeof what, "fgets of %u", n);
          break;
        case UNGETC: case UNGETWC: {  // one read, put back, and read again
          int get = q == UNGETC ? GETC : GETWC;
          r[w] = DO(w, get, f[w]);
          if (r[w] != (q == UNGETC ? 0xffffffffu : 0xffff)) r[w] = DO(w, q, x % 3 ? r[w] : 'q', f[w]);
          h[w] = DO(w, TELL, f[w]) ^ DO(w, get, f[w]) << 16;
          break;
        }
        case WRITE: {
          uint32_t a = 1 + x % 8, m = sizes[y % 9] / a + 1, z = cs + (uint32_t)o;
          for (uint32_t k = 0; k < a * m; k++) ((uint8_t *)RC32_H(b))[k] = rnd(&z) % 12 ? 'a' + k % 26 : '\n';
          r[w] = DO(w, WRITE, b, a, m, f[w]);
          snprintf(what, sizeof what, "fwrite %u x %u", a, m);
          break;
        }
        case PUTC: r[w] = DO(w, PUTC, x % 9 ? 0xffffff41 + x % 26 : '\n', f[w]); break;
        case PUTWC: r[w] = DO(w, PUTWC, x % 9 ? 'A' + x % 160 : y % 700, f[w]) & 0xffff; break;
        case PUTS: r[w] = DO(w, PUTS, text(x % 5 ? "a line\nand another\r\n" : ""), f[w]); break;
        case PRINTF: case VPRINTF: {
          double d = 1.25 * (x % 1000);
          uint32_t v[2], list = p->pos[w] + 16;
          memcpy(v, &d, 8);
          if (q == VPRINTF) {
            w32_wr32(list, text("some")), w32_wr32(list + 4, x);
            r[w] = DO(w, VPRINTF, f[w], text("%s %d\n"), list);
          } else if (x % 3 == 0) {
            r[w] = DO(w, PRINTF, f[w], text("%s=%d %5.2f\n"), text("name"), x, v[0], v[1]);
          } else if (x % 3 == 1) {
            r[w] = DO(w, PRINTF, f[w], text("%e|%S\n"), v[0], v[1], wide("wide"));  // (the CRT's own makes it)
          } else {
            r[w] = DO(w, PRINTF, f[w], text("%*s"), y % 9000, text("far\n"));
          }
          break;
        }
        case SEEK: {
          int from = (int)(x % 3), to = from == 0 ? (int)(y % 20000) : from == 1 ? (int)(y % 300) - 150 : -(int)(y % 5000);
          if (wine) to = from == 2 ? 0 : abs(to);  // (one that fails keeps what it had read)
          if (w16) to &= ~1;
          r[w] = DO(w, SEEK, f[w], (uint32_t)to, (uint32_t)from);
          snprintf(what, sizeof what, "fseek %d from %d", to, from);
          break;
        }
        case SEEK64: {
          int to = (int)(y % 21000 & (w16 ? ~1u : ~0u)) - 100;
          if (wine) to = abs(to);
          r[w] = DO(w, SEEK64, f[w], (uint32_t)to, (uint32_t)(to >> 31), 0);
          snprintf(what, sizeof what, "_fseeki64 %d", to);
          break;
        }
        case TELL64: r[w] = DO(w, TELL64, f[w]), h[w] = (uint32_t)c->r[2]; break;
        case GETPOS: r[w] = DO(w, GETPOS, f[w], p->pos[w]), h[w] = w32_rd32(p->pos[w]) ^ w32_rd32(p->pos[w] + 4); break;
        case SETPOS: r[w] = (w32_wr64(p->pos[w], y % 9000 & (w16 ? ~1u : ~0u)), DO(w, SETPOS, f[w], p->pos[w])); break;
        case ISEOF: case ISERR: r[w] = DO(w, q, f[w]) != 0; break;
        case REWIND: DO(w, REWIND, f[w]), r[w] = 0; break;
        case LOCK: DO(w, LOCK, f[w]), r[w] = DO(w, TELL, f[w]), DO(w, UNLOCK, f[w]); break;
        case SETMODE: r[w] = DO(w, SETMODE, DO(w, FILENO, f[w]), x % 2 ? 0x4000 : 0x8000); break;
        case FSTAT:
          r[w] = DO(w, FSTAT, DO(w, FILENO, f[w]), b);
          n = 48;
          if (!wr) memset(RC32_H(b + 24), 0, 8);  // (when it was last read, which is when this side read it)
          for (int k = 24; k < 48; k += 8)  // the same second, or the next
            if (wr) memset(RC32_H(b + (uint32_t)k), 0, 8);
          if (wine)  // (its device and its links are other numbers: the mode and the times are asked, and the size where nothing
            // can be waiting: it writes that out at a line's end)
            memset(RC32_H(b), 0, 6), memset(RC32_H(b + 8), 0, wr ? 16 : 12);
          break;
        case GETWC: r[w] = DO(w, GETWC, f[w]) & 0xffff; break;
        default: r[w] = DO(w, q, f[w]);
      }
      e[w] = w32_rd32(err_at);
    }
    __atomic_fetch_add(&calls, 1, __ATOMIC_RELAXED);
    if (q != READ && q != GETS && q != WRITE && q != SEEK && q != SEEK64) snprintf(what, sizeof what, "%s", fns[q].name);
    if (t == shown) fprintf(stderr, "  %u: %d %s: %d %x, the CRT's %d %x\n", p->seed, o, what, (int)r[1], h[1], (int)r[0], h[0]);
    if (r[0] != r[1] || h[0] != h[1] || e[0] != e[1] || memcmp(RC32_H(p->buf[0]), RC32_H(p->buf[1]), n)) {
      bad = 1;
      if (q == FSTAT && getenv("FILE_ONE"))
        for (uint32_t j = 0; j < 48; j += 4) fprintf(stderr, " %u:%x/%x", j, w32_rd32(p->buf[1] + j), w32_rd32(p->buf[0] + j));
      FAIL("file %ld \"%s\" kind %d size %d, call %d, %s: %d, 0x%x, errno %u; the CRT's %d, 0x%x, %u%s", t, mode, kind, size, o,
           what, (int)r[1], h[1], e[1], (int)r[0], h[0], e[0], r[0] == r[1] ? "; or other bytes" : "");
    }
    if (unbuffered && both && DO(0, ISERR, f[0])) break;  // (a flush doesn't make such a stream ready to read: no more of it)
  }
  uint32_t closed[2];
  long n[2];
  char *d[2];
  for (int w = 0; w < 2; w++) closed[w] = DO(w, CLOSE, f[w]);
  for (int w = 0; w < 2; w++) d[w] = whole(p->name[w], &n[w]);
  if (!bad && (closed[0] != closed[1] || n[0] != n[1] || (n[0] > 0 && memcmp(d[0], d[1], (size_t)n[0]))))
    FAIL("file %ld \"%s\" kind %d size %d: closed with %d and %ld bytes on the disk, the CRT's with %d and %ld, or other ones", t, mode,
         kind, size, (int)closed[1], n[1], (int)closed[0], n[0]);
  free(d[0]), free(d[1]);
}

static place *place_new(uint32_t k) {
  place *p = calloc(1, sizeof *p);
  for (int w = 0; w < 2; w++) {
    p->buf[w] = w32_heap_alloc(ROOM), p->pos[w] = w32_heap_alloc(64);
    snprintf(p->name[w], sizeof p->name[w], "C:\\probe\\%s%u.bin", w ? "n" : "t", k);
  }
  p->seed = k + 1;
  return p;
}
static void *some(void *arg) {
  rc_ctx *c = rc32_thread_ctx();
  err_at = run(c, f_errno, 0, 0);
  place *p = place_new((uint32_t)(uintptr_t)arg);
  for (long t = 0; t < rounds; t++) one(c, p, t);
  free(p);
  rc32_thread_end();
  return 0;
}

// What C leaves open and a program does all the same: reading what is open for writing, and the other way round, and
// anything with a FILE that is closed
static void misuse(rc_ctx *c) {
  place *p = place_new(100);
  static const char *const m[] = {"r", "w", "rb", "wb", "r+b", "ab"};
  static const int asked[] = {READ, GETC, GETS, WRITE, PUTC, PUTS, PRINTF, UNGETC, TELL, ISEOF, ISERR, SEEK, TELL, FLUSH, REWIND, ISERR};
  for (int k = 0; k < 6 && !wine; k++) {
    for (int w = 0; w < 2; w++) make(p->name[w], 9, 1, 300), p->f[w] = open_by(c, w, 0, p->name[w], m[k], p->pos[0]);
    for (int closed = 0; closed < 2; closed++) {
      for (size_t j = 0; j < sizeof asked / sizeof asked[0]; j++) {
        uint32_t r[2], e[2];
        int q = asked[j];
        for (int w = 0; w < 2; w++) {
          uint32_t b = p->buf[w], f = p->f[w];
          w32_wr32(err_at, 99);
          if (closed && w == 0) {  // (what a closed FILE says is the native side's own: it fails, and nothing breaks)
            r[0] = q == READ || q == GETS || q == WRITE || q == ISEOF || q == ISERR ? 0 : 0xffffffffu;
            continue;
          }
          switch (q) {
            case READ: case WRITE: r[w] = DO(w, q, b, 1, 10, f); break;
            case GETS: r[w] = DO(w, q, b, 10, f) == b; break;
            case PUTC: case UNGETC: r[w] = DO(w, q, 'a', f); break;
            case PUTS: r[w] = DO(w, q, text("some"), f); break;
            case PRINTF: r[w] = DO(w, q, f, text("some")); break;
            case SEEK: r[w] = DO(w, q, f, 5, 0); break;
            case ISEOF: case ISERR: r[w] = DO(w, q, f) != 0; break;
            default: r[w] = DO(w, q, f);
          }
          if (q == REWIND || (closed && q == FLUSH)) r[w] = 0xffffffffu;
          e[w] = w32_rd32(err_at);
        }
        calls++;
        if (r[0] != r[1] || (!closed && e[0] != e[1]))
          FAIL("misuse \"%s\"%s, call %zu, %s: %d, errno %u; the CRT's %d, %u", m[k], closed ? " closed" : "", j, fns[q].name, (int)r[1],
               e[1], (int)r[0], e[0]);
      }
      if (!closed)
        for (int w = 0; w < 2; w++) DO(w, CLOSE, p->f[w]);
    }
  }
  free(p);
}

// Names as the seam has them: the bytes on the disk for the narrow functions, UTF-16 for the wide ones; and streams
// that are the CRT's own handed to the native functions
static void names(rc_ctx *c) {
  static const char *const all[] = {"plain", "Bl\xc3\xbc\xc3\xb6", "\xe6\x97\xa5\xe6\x9c\xac", "\xf0\x9f\x8e\xb8 a.exe", "caf\xe9", "\x96", "a\xc3", "sp ace.TXT"};
  uint32_t b = w32_heap_alloc(256), to = w32_heap_alloc(8);
  char win[200], host[4096];
  for (int k = 0; k < 8; k++) {
    snprintf(win, sizeof win, "C:\\probe\\%s", all[k]);
    w32_path(win, host, sizeof host);
    FILE *h = fopen(host, "wb");
    if (!h) continue;  // (a Mac's disk takes UTF-8 alone)
    fputs("seven b", h), fclose(h);
    for (uint32_t how = 0; how < 5; how++)
      for (int w = 0; w < 2; w++) {
        uint32_t f = open_by(c, w, how, win, "rb", to);
        memset(RC32_H(b), 0, 256);
        // the CRT's own, by the native functions
        if (!f || DO(1, READ, b, 1, 100, f) != 7 || memcmp(RC32_H(b), "seven b", 7) || DO(1, TELL, f) != 7 || !DO(1, ISEOF, f) ||
            DO(1, SEEK, f, 2, 0) || DO(1, GETC, f) != 'v' || DO(1, CLOSE, f))
          FAIL("the name %d opened in way %u by side %d", k, how, w);
        calls += 7;
      }
    for (int q = STAT; q <= WSTAT; q++) {
      uint32_t r[2];
      for (int w = 0; w < 2; w++) {
        memset(RC32_H(b + 64 * (uint32_t)w), 0xee, 64);
        r[w] = DO(w, q, q == WSTAT ? wide(win) : text(win), b + 64 * (uint32_t)w);
        if (wine) memset(RC32_H(b + 64 * (uint32_t)w + 10), 0, 6);  // (no owner, and a gap, which it fills)
        if (wine && q != STAT32) memset(RC32_H(b + 64 * (uint32_t)w + 20), 0, 4);
      }
      if (r[0] || r[1] || memcmp(RC32_H(b), RC32_H(b + 64), 64)) {
        FAIL("%s of the name %d: %d, the CRT's %d, or other values", fns[q].name, k, (int)r[1], (int)r[0]);
        for (uint32_t j = 0; j < 64; j += 4) fprintf(stderr, " %u:%x/%x", j, w32_rd32(b + 64 + j), w32_rd32(b + j));
        fputc('\n', stderr);
      }
    }
    unlink(host);
  }
}
// _stat of names that aren't a plain file's
static void odd_names(rc_ctx *c) {
  static const char *const all[] = {"C:\\", "C:", ".", "..", "\\", "\\probe", "C:/probe/", "C:\\probe\\.", "probe", "C:\\probe\\*", "C:\\prob?",
                                    "\\\\?\\C:\\probe", "D:\\", "C:\\none\\none", "C:\\probe\\x.bat", "C:\\probe\\x.bat\\", "C:\\probe\\ro", " ", "NUL"};
  char host[4096];
  uint32_t b = w32_heap_alloc(256);
  fclose(fopen(w32_path("C:\\probe\\x.bat", host, sizeof host), "wb")), fclose(fopen(w32_path("C:\\probe\\ro", host, sizeof host), "wb"));
  chmod(host, 0444);
  for (size_t k = 0; k < sizeof all / sizeof all[0]; k++)
    for (int q = STAT; q <= WSTAT; q++) {
      uint32_t r[2], e[2];
      for (int w = 0; w < 2; w++) {
        w32_wr32(err_at, 99);
        memset(RC32_H(b + 64 * (uint32_t)w), wine ? 0 : 0xee, 64);
        r[w] = DO(w, q, q == WSTAT ? wide(all[k]) : text(all[k]), b + 64 * (uint32_t)w);
        e[w] = w32_rd32(err_at);
      }
      calls++;
      if (k == 2 || (wine && (k < 5 || k == 6 || k == 11 || k == 12 || k == 15))) continue;  // (".": the seam's search finds
      // none for Microsoft's; Wine's: win-x86/crt/wine/README.md)
      if (r[0] != r[1] || e[0] != e[1] || memcmp(RC32_H(b), RC32_H(b + 64), 64)) {
        FAIL("%s \"%s\": %d, errno %d; the CRT's %d, %d, or other values", fns[q].name, all[k], (int)r[1], (int)e[1], (int)r[0], (int)e[0]);
        for (uint32_t j = 0; j < 64; j += 4) fprintf(stderr, " %u:%x/%x", j, w32_rd32(b + 64 + j), w32_rd32(b + j));
        fputc('\n', stderr);
      }
    }
  for (uint32_t n = 1; n < 40; n++) {
    uint32_t r[2], e[2];
    for (int w = 0; w < 2; w++) {
      w32_wr32(err_at, 99);
      memset(RC32_H(b + 64 * (uint32_t)w), 0x55, 64);
      r[w] = DO(w, CWD, b + 64 * (uint32_t)w, n) != 0;
      e[w] = w32_rd32(err_at);
    }
    calls++;
    if (r[0] != r[1] || e[0] != e[1] || ((r[0] || !wine) && memcmp(RC32_H(b), RC32_H(b + 64), 64)))
      FAIL("_getcwd into %u bytes: %u, errno %u; the CRT's %u, %u; \"%.40s\" and \"%.40s\"", n, r[1], e[1], r[0], e[0], (char *)RC32_H(b + 64), (char *)RC32_H(b));
  }
}

static double now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static void timed(rc_ctx *c) {
  uint32_t b = w32_heap_alloc(ROOM);
  make("C:\\probe\\big.txt", 5, 1, 4000000);
  for (int w = 0; w < 2; w++) {
    double best[4] = {1e18, 1e18, 1e18, 1e18};
    for (int rep = 0; rep < 4; rep++) {
      double t = now_ns(), u;
      uint32_t f = DO(w, OPEN, text("C:\\probe\\big.txt"), text("r"));
      while (DO(w, GETS, b, 5000, f)) {}
      DO(w, CLOSE, f);
      u = now_ns(), best[0] = u - t < best[0] ? u - t : best[0], t = u;
      f = DO(w, OPEN, text("C:\\probe\\big.txt"), text("rb"));
      while (DO(w, READ, b, 1, 1000, f) == 1000) {}
      DO(w, CLOSE, f);
      u = now_ns(), best[1] = u - t < best[1] ? u - t : best[1], t = u;
      for (int k = 0; k < 200; k++) {
        f = DO(w, OPEN, text("C:\\probe\\big.txt"), text("rb"));
        DO(w, READ, b, 1, 100, f);
        DO(w, CLOSE, f);
      }
      u = now_ns(), best[2] = (u - t) / 200 < best[2] ? (u - t) / 200 : best[2], t = u;
      f = DO(w, OPEN, text("C:\\probe\\out.txt"), text("w"));
      for (uint32_t k = 0; k < 50000; k++) DO(w, PRINTF, f, text("%d %s\n"), k, text("some text"));
      DO(w, CLOSE, f);
      u = now_ns(), best[3] = (u - t) / 50000 < best[3] ? (u - t) / 50000 : best[3];
    }
    fprintf(stderr, "bench files, %s: 4 MB of text by fgets %.1f ms, 4 MB by fread of 1000 %.1f ms, open, read 100 and close %.1f us, "
            "fprintf %.0f ns\n", w ? "native" : "translated", best[0] / 1e6, best[1] / 1e6, best[2] / 1e3, best[3]);
  }
}

int crt_file_probe(rc_ctx *c, int verbose, int bench) {
  uint32_t base = rc32_image_base("msvcr100.dll");
  char host[4096];
  for (int k = 0; k < NF; k++) {
    uint32_t g = rc32_image_export(base, fns[k].name);
    if (!g) continue;  // (one Microsoft's msvcp100 asks for, and Wine's not)
    side[0][k] = rc32_image_translated("msvcr100.dll", fns[k].name);
    side[1][k] = rc32_lookup(g);
    if (!side[0][k] || !side[1][k] || side[0][k] == side[1][k]) {
      fprintf(stderr, "FAIL files: %s is not overridden (LP_NATIVE_FILES)\n", fns[k].name);
      return 1;
    }
  }
  f_errno = rc32_image_translated("msvcr100.dll", "_errno");
  err_at = run(c, f_errno, 0, 0);
  mkdir(w32_path("C:\\probe", host, sizeof host), 0755);
  make("C:\\probe\\t.bin", 5, 1, 100);
  uint32_t f = DO(0, OPEN, text("C:\\probe\\t.bin"), text("rb")), b = w32_heap_alloc(16);
  wine = !DO(0, GETS, b, 1, f);
  DO(0, CLOSE, f);
  misuse(c), names(c), odd_names(c);
  const char *n = getenv("FILE_ROUNDS");
  if (n) rounds = atol(n);
  if ((n = getenv("FILE_ONE"))) shown = atol(n), rounds = shown + 1;
  pthread_t t[4];
  for (uintptr_t k = 0; k < 4; k++) pthread_create(&t[k], 0, some, (void *)k);
  for (int k = 0; k < 4; k++) pthread_join(t[k], 0);
  if (bench) timed(c);
  if (verbose || fails)
    fprintf(stderr, "files: %d functions by both sides (%s pair), %ld calls each: %ld wrong\n", NF, wine ? "Wine's" : "Microsoft's",
            calls, fails);
  return fails != 0;
}
