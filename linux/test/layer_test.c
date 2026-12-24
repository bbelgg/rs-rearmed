// The Darwin layer by itself: each function called as the game calls it, with Darwin's layouts and numbers.
// `make -C linux check` builds and runs it; it needs no game.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "rs_audio_host.h"   // the shared audio policy's calls, which the layer answers
#include "rs_audio_input.h"

static int g_failed;

#define CHECK(what)                                                  \
  do {                                                               \
    if (!(what)) {                                                   \
      printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #what);       \
      g_failed++;                                                    \
    }                                                                \
  } while (0)

// The layer's functions, by the names the image imports them by.
#define FN(type, symbol) ((type)dw_function(symbol))

static void test_tables(void) {
  size_t nf, nd;
  const dw_entry *f = dw_functions(&nf), *d = dw_objects(&nd);
  CHECK(nf >= 5 && nd >= 5);
  for (size_t i = 0; i < nf; i++) {
    CHECK(f[i].symbol[0] == '_' && f[i].at);
    for (size_t k = 0; k < i; k++) CHECK(strcmp(f[i].symbol, f[k].symbol) != 0);  // one answer to a name
    CHECK(!dw_data(f[i].symbol));
  }
  for (size_t i = 0; i < nd; i++) CHECK(d[i].symbol[0] == '_' && d[i].at);
  CHECK(!dw_function("_no_such_import") && !dw_data("_no_such_import"));
}

static void test_errno(void) {
  int *(*error)(void) = FN(int *(*)(void), "___error");
  CHECK(error != NULL);
  errno = EAGAIN;
  CHECK(*error() == 35);  // Darwin's EAGAIN
  CHECK(errno == 0);      // moved, not copied
  CHECK(*error() == 35);  // and it stays until the host fails again
  *error() = 0;           // the game clears it before a call it means to check
  CHECK(*error() == 0);
  errno = ETIMEDOUT;
  CHECK(*error() == 60);
  errno = EDEADLK;
  CHECK(*error() == 11);
  errno = ENOENT;
  CHECK(*error() == 2);
  errno = ENOMEDIUM;  // no name on Darwin: EIO
  CHECK(*error() == 5);
  CHECK(dw_errno_from_host(0) == 0 && dw_errno_from_host(EOPNOTSUPP) == 45 && dw_errno_from_host(100000) == 5);
}

static void test_pthread(void) {
  int (*key_create)(unsigned long *, void (*)(void *)) = FN(int (*)(unsigned long *, void (*)(void *)), "_pthread_key_create");
  unsigned long key = ~0ul;
  CHECK(key_create(&key, NULL) == 0);
  CHECK(key >> 32 == 0);  // all 8 bytes of Darwin's key written
  CHECK(pthread_setspecific((pthread_key_t)key, &key) == 0 && pthread_getspecific((pthread_key_t)key) == &key);

  int (*settype)(pthread_mutexattr_t *, int) = FN(int (*)(pthread_mutexattr_t *, int), "_pthread_mutexattr_settype");
  // Darwin's objects, which the game has room for: 16 bytes of attributes and 64 of mutex.
  union { pthread_mutexattr_t host; char darwin[16]; } attr;
  union { pthread_mutex_t host; char darwin[64]; } mutex;
  CHECK(sizeof attr == 16 && sizeof mutex == 64);
  pthread_mutexattr_init(&attr.host);
  CHECK(settype(&attr.host, 2) == 0);  // Darwin's PTHREAD_MUTEX_RECURSIVE
  pthread_mutex_init(&mutex.host, &attr.host);
  CHECK(pthread_mutex_lock(&mutex.host) == 0 && pthread_mutex_lock(&mutex.host) == 0);  // a second lock is granted
  pthread_mutex_unlock(&mutex.host);
  pthread_mutex_unlock(&mutex.host);
  pthread_mutex_destroy(&mutex.host);
  CHECK(settype(&attr.host, 1) == 0);  // Darwin's PTHREAD_MUTEX_ERRORCHECK
  pthread_mutex_init(&mutex.host, &attr.host);
  CHECK(pthread_mutex_lock(&mutex.host) == 0 && pthread_mutex_lock(&mutex.host) == EDEADLK);  // and refused here
  pthread_mutex_unlock(&mutex.host);
  pthread_mutex_destroy(&mutex.host);
  CHECK(settype(&attr.host, 3) == 22);
  pthread_mutexattr_destroy(&attr.host);

  CHECK(FN(int (*)(int), "_sched_get_priority_min")(1) == 15 && FN(int (*)(int), "_sched_get_priority_max")(1) == 47);
}

static void test_objects(void) {
  CHECK(*(FILE **)dw_data("___stderrp") == stderr && *(FILE **)dw_data("___stdoutp") == stdout &&
        *(FILE **)dw_data("___stdinp") == stdin);
  uintptr_t guard = *(uintptr_t *)dw_data("___stack_chk_guard");
  CHECK(guard != 0 && (guard & 0xff) == 0);
  char buf[8] = "1234567";
  FN(void (*)(void *, size_t), "___bzero")(buf, 4);
  CHECK(!memcmp(buf, "\0\0\0\0" "567", 8));
}

static void test_rune(void) {
  // Darwin's layout: the image reads these offsets itself.
  CHECK(offsetof(struct dw_rune_locale, runetype) == 60 && offsetof(struct dw_rune_locale, maplower) == 1084 &&
        offsetof(struct dw_rune_locale, mapupper) == 2108 && offsetof(struct dw_rune_locale, runetype_ext) == 3136 &&
        sizeof(struct dw_rune_locale) == 3208);
  const struct dw_rune_locale *t = dw_data("__DefaultRuneLocale");
  enum { A = 0x100, D = 0x400, L = 0x1000, P = 0x2000, S = 0x4000, U = 0x8000, X = 0x10000 };
  CHECK(!memcmp(t->magic, "RuneMagA", 8));
  CHECK((t->runetype['A'] & (A | U | L | X | 0xff)) == (A | U | X | 10));  // a hex digit keeps its value
  CHECK((t->runetype['z'] & (A | U | L | X)) == (A | L));
  CHECK((t->runetype['7'] & (D | X | A | 0xff)) == (D | X | 7));
  CHECK((t->runetype[' '] & S) && (t->runetype['\n'] & S) && (t->runetype['~'] & P) && !t->runetype[0x80]);
  CHECK(t->maplower['Q'] == 'q' && t->mapupper['q'] == 'Q' && t->maplower['1'] == '1' && t->mapupper[0xe9] == 0xe9);
  int (*maskrune)(int, unsigned long) = FN(int (*)(int, unsigned long), "___maskrune");
  CHECK(maskrune('x', A) == A && maskrune('x', D) == 0 && maskrune(0x3b1, A) == 0);
  CHECK(FN(int (*)(int), "___tolower")('Q') == 'q' && FN(int (*)(int), "___toupper")(0x3b1) == 0x3b1);
}

// The wall clock is g_ahead seconds ahead of the kernel's (the Makefile's --wrap=clock_gettime): a wait begun by it
// goes on as if the clock were set back by as much once the wait has begun.
static time_t g_ahead;
int __real_clock_gettime(clockid_t clock, struct timespec *t);
int __wrap_clock_gettime(clockid_t clock, struct timespec *t) {
  int r = __real_clock_gettime(clock, t);
  if (clock == CLOCK_REALTIME) t->tv_sec += g_ahead;
  return r;
}

// A mutex and a condition as Darwin's static initializers leave them: a signature and zeros.
static void test_static_initializers(void) {
  union { pthread_mutex_t host; uint64_t darwin[8]; } m = {.darwin = {0x32AAABA7}};
  union { pthread_cond_t host; uint64_t darwin[6]; } c = {.darwin = {0x3CB0B1BB}};
  int (*lock)(pthread_mutex_t *) = FN(int (*)(pthread_mutex_t *), "_pthread_mutex_lock");
  int (*trylock)(pthread_mutex_t *) = FN(int (*)(pthread_mutex_t *), "_pthread_mutex_trylock");
  int (*unlock)(pthread_mutex_t *) = FN(int (*)(pthread_mutex_t *), "_pthread_mutex_unlock");
  CHECK(lock(&m.host) == 0);
  CHECK(trylock(&m.host) == 16);  // EBUSY: it is a mutex now, and held
  CHECK(unlock(&m.host) == 0 && trylock(&m.host) == 0 && unlock(&m.host) == 0);
  union { pthread_mutex_t host; uint64_t darwin[8]; } r = {.darwin = {0x32AAABA2}};  // the recursive initializer
  CHECK(lock(&r.host) == 0 && lock(&r.host) == 0 && unlock(&r.host) == 0 && unlock(&r.host) == 0);
  CHECK(FN(int (*)(pthread_mutex_t *), "_pthread_mutex_destroy")(&r.host) == 0);

  int (*timedwait)(pthread_cond_t *, pthread_mutex_t *, const struct timespec *) =
      FN(int (*)(pthread_cond_t *, pthread_mutex_t *, const struct timespec *), "_pthread_cond_timedwait");
  struct timespec past = {1, 0};
  lock(&m.host);
  CHECK(timedwait(&c.host, &m.host, &past) == 60);  // Darwin's ETIMEDOUT
  unlock(&m.host);
  CHECK(FN(int (*)(pthread_cond_t *), "_pthread_cond_signal")(&c.host) == 0);
  union { pthread_cond_t host; uint64_t darwin[6]; } c2 = {.darwin = {0x3CB0B1BB}};
  CHECK(FN(int (*)(pthread_cond_t *), "_pthread_cond_broadcast")(&c2.host) == 0 && c2.darwin[0] != 0x3CB0B1BB);
}

static double steady_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

// A condition's wait until a time and its wait for a while: neither is longer for a clock set back meanwhile, as on
// macOS.
static void test_timed_waits(void) {
  typedef int (*timed)(pthread_cond_t *, pthread_mutex_t *, const struct timespec *);
  timed until = FN(timed, "_pthread_cond_timedwait"), for_a_while = FN(timed, "_pthread_cond_timedwait_relative_np");
  pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t c = PTHREAD_COND_INITIALIZER;
  const struct timespec tenth = {0, 100000000};
  pthread_mutex_lock(&m);
  for (g_ahead = 0; g_ahead <= 3; g_ahead += 3) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += tenth.tv_nsec;
    if (t.tv_nsec >= 1000000000L) t.tv_sec++, t.tv_nsec -= 1000000000L;
    double t0 = steady_ms();
    CHECK(until(&c, &m, &t) == 60);
    double t1 = steady_ms();
    CHECK(for_a_while(&c, &m, &tenth) == 60);
    double t2 = steady_ms();
    CHECK(t1 - t0 >= 90 && t1 - t0 < 1000);
    CHECK(t2 - t1 >= 99 && t2 - t1 < 1000);
  }
  g_ahead = 0;
  CHECK(until(&c, &m, &(struct timespec){0, 1000000000L}) == 22);  // EINVAL
  pthread_mutex_unlock(&m);
}

// Darwin's recursive initializer, made on first use by several threads at once: each locks it twice, which a mutex
// seen before its kind (a normal one) would never return from. (x86-64 and qemu-user order memory strongly, so this
// runs the path concurrently rather than proving arm64's ordering.)
typedef union { pthread_mutex_t host; uint64_t darwin[8]; } darwin_mutex;
static darwin_mutex g_race;
static pthread_barrier_t g_race_start;
static void *race_body(void *arg) {
  int (*lock)(pthread_mutex_t *) = FN(int (*)(pthread_mutex_t *), "_pthread_mutex_lock");
  int (*unlock)(pthread_mutex_t *) = FN(int (*)(pthread_mutex_t *), "_pthread_mutex_unlock");
  pthread_barrier_wait(&g_race_start);
  int ok = lock(&g_race.host) == 0 && lock(&g_race.host) == 0 && unlock(&g_race.host) == 0 && unlock(&g_race.host) == 0;
  *(int *)arg = ok;
  return NULL;
}

static void test_static_initializer_race(void) {
  enum { THREADS = 6, ROUNDS = 100 };
  int all = 1;
  for (int round = 0; round < ROUNDS && all; round++) {
    g_race = (darwin_mutex){.darwin = {0x32AAABA2}};
    pthread_barrier_init(&g_race_start, NULL, THREADS);
    pthread_t t[THREADS];
    int ok[THREADS];
    for (int k = 0; k < THREADS; k++) pthread_create(&t[k], NULL, race_body, &ok[k]);
    for (int k = 0; k < THREADS; k++) pthread_join(t[k], NULL), all &= ok[k];
    pthread_barrier_destroy(&g_race_start);
  }
  CHECK(all);
}

static void *thread_body(void *arg) {
  *(unsigned *)arg = FN(unsigned (*)(pthread_t), "_pthread_mach_thread_np")(pthread_self());
  FN(int (*)(const char *), "_pthread_setname_np")("a name longer than fifteen characters");
  return arg;
}

static void test_threads(void) {
  union { pthread_attr_t host; char darwin[64]; } attr;
  CHECK(sizeof attr == 64);
  pthread_attr_init(&attr.host);
  CHECK(FN(int (*)(pthread_attr_t *, int), "_pthread_attr_setdetachstate")(&attr.host, 1) == 0);  // Darwin's joinable
  CHECK(FN(int (*)(pthread_attr_t *, int), "_pthread_attr_setschedpolicy")(&attr.host, 4) == 0);  // Darwin's SCHED_FIFO
  CHECK(FN(int (*)(pthread_attr_t *, int), "_pthread_attr_setinheritsched")(&attr.host, 2) == 0);
  CHECK(FN(int (*)(pthread_attr_t *, int), "_pthread_attr_setscope")(&attr.host, 1) == 0);
  pthread_t t;
  unsigned id = 0;
  void *result = NULL;
  pthread_attr_setstacksize(&attr.host, 32768);  // and with a stack too small for this host: it gets a larger one
  // a thread asked for with a real-time policy starts all the same
  CHECK(FN(int (*)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *), "_pthread_create")(&t, &attr.host, thread_body, &id) == 0);
  int (*join)(pthread_t, void **) = FN(int (*)(pthread_t, void **), "_pthread_join");
  int (*detach)(pthread_t) = FN(int (*)(pthread_t), "_pthread_detach");
  CHECK(join(t, &result) == 0 && result == &id && id != 0);
  CHECK(join((pthread_t)0, NULL) == 3);  // no such thread: ESRCH, not a fault
  CHECK(detach((pthread_t)0) == 3);
  // A thread joined, then joined again and detached, as the game's thread objects do: no such thread, as macOS
  // answers, not a read of the handle. With a stack beyond glibc's cache of stacks (40 MB; the translated build's are
  // 64 MB) it is unmapped by the first join, and the second would fault.
  pthread_attr_setstacksize(&attr.host, 64u << 20);
  CHECK(FN(int (*)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *), "_pthread_create")(&t, &attr.host, thread_body, &id) == 0);
  CHECK(join(t, NULL) == 0);
  CHECK(join(t, NULL) == 3 && detach(t) == 3);
  // and one detached while it runs can't be joined after
  CHECK(FN(int (*)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *), "_pthread_create")(&t, &attr.host, thread_body, &id) == 0);
  CHECK(detach(t) == 0 && join(t, NULL) == 3 && detach(t) == 3);
  CHECK(id != FN(unsigned (*)(pthread_t), "_pthread_mach_thread_np")(pthread_self()));
  CHECK(FN(unsigned (*)(pthread_t), "_pthread_mach_thread_np")((pthread_t)0) == 0);  // no thread, no port
  CHECK(FN(int (*)(pthread_attr_t *, int), "_pthread_attr_setdetachstate")(&attr.host, 7) == 22);
  // a stack size as Darwin takes it: 64 KB, as the game asks for a thread when a tone changes, below glibc's least on
  // arm64 (128 KB), taken and made that least; not a whole number of pages, or below Darwin's 8 KB, refused
  int (*setstack)(pthread_attr_t *, size_t) = FN(int (*)(pthread_attr_t *, size_t), "_pthread_attr_setstacksize");
  size_t stack = 0;
  CHECK(setstack(&attr.host, 0x10000) == 0);
  CHECK(!pthread_attr_getstacksize(&attr.host, &stack) && stack >= 0x10000 && stack >= (size_t)PTHREAD_STACK_MIN);
  CHECK(setstack(&attr.host, 8192) == 0 && setstack(&attr.host, 4096) == 22 && setstack(&attr.host, 0x10001) == 22);
  CHECK(FN(int (*)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *), "_pthread_create")(&t, &attr.host, thread_body, &id) == 0);
  CHECK(join(t, NULL) == 0);
  pthread_attr_destroy(&attr.host);
  int policy = 0, priority[2] = {0, 0}, want[2] = {40, 0};
  CHECK(FN(int (*)(pthread_t, int, const int *), "_pthread_setschedparam")(pthread_self(), 2, want) == 0);
  CHECK(FN(int (*)(pthread_t, int *, int *), "_pthread_getschedparam")(pthread_self(), &policy, priority) == 0);
  CHECK(policy == 2 && priority[0] == 40);  // read back as the game set them
}

static void test_mach(void) {
  uint64_t (*now)(void) = FN(uint64_t (*)(void), "_mach_absolute_time");
  uint32_t timebase[2] = {0, 0};
  CHECK(FN(int (*)(uint32_t *), "_mach_timebase_info")(timebase) == 0 && timebase[0] == 1 && timebase[1] == 1);
  uint64_t a = now(), b = now();
  CHECK(a > 0 && b >= a && b - a < 1000000000ull);
  unsigned sem = 0, other = 0, type = 0;
  int (*create)(unsigned, unsigned *, int, int) = FN(int (*)(unsigned, unsigned *, int, int), "_semaphore_create");
  int (*sem_signal)(unsigned) = FN(int (*)(unsigned), "_semaphore_signal");
  int (*sem_wait)(unsigned) = FN(int (*)(unsigned), "_semaphore_wait");
  int (*destroy)(unsigned, unsigned) = FN(int (*)(unsigned, unsigned), "_semaphore_destroy");
  CHECK(create(0x103, &sem, 0, 1) == 0 && create(0x103, &other, 0, 0) == 0 && sem != 0 && sem != other);
  CHECK(sem_wait(sem) == 0);  // its first unit
  CHECK(sem_signal(sem) == 0 && sem_wait(sem) == 0);
  CHECK(FN(int (*)(unsigned, unsigned, unsigned *), "_mach_port_type")(0x103, sem, &type) == 0 && type == 0x10000);
  CHECK(destroy(0x103, sem) == 0 && destroy(0x103, sem) == 4 && sem_signal(sem) == 4);  // KERN_INVALID_ARGUMENT
  CHECK(FN(int (*)(unsigned, unsigned, unsigned *), "_mach_port_type")(0x103, sem, &type) == 15);
  destroy(0x103, other);

  int32_t v = 5;
  int64_t w = 7;
  CHECK(FN(int32_t (*)(int32_t, int32_t *), "_OSAtomicAdd32")(-2, &v) == 3 && v == 3);
  CHECK(FN(int32_t (*)(int32_t *), "_OSAtomicIncrement32")(&v) == 4 && FN(int32_t (*)(int32_t *), "_OSAtomicDecrement32")(&v) == 3);
  CHECK(FN(_Bool (*)(int32_t, int32_t, int32_t *), "_OSAtomicCompareAndSwap32")(3, 9, &v) && v == 9);
  CHECK(!FN(_Bool (*)(int32_t, int32_t, int32_t *), "_OSAtomicCompareAndSwap32")(3, 1, &v) && v == 9);
  CHECK(FN(_Bool (*)(int64_t, int64_t, int64_t *), "_OSAtomicCompareAndSwap64")(7, 1ll << 40, &w) && w == 1ll << 40);
}

static void test_sysctl(void) {
  int (*byname)(const char *, void *, size_t *, void *, size_t) =
      FN(int (*)(const char *, void *, size_t *, void *, size_t), "_sysctlbyname");
  int (*numbered)(const int *, unsigned, void *, size_t *, void *, size_t) =
      FN(int (*)(const int *, unsigned, void *, size_t *, void *, size_t), "_sysctl");
  int64_t mem = 0;
  int32_t cpus = 0, sse2 = -1, hz32 = 0;
  char os[16] = "", machine[2];
  size_t n = sizeof mem;
  CHECK(byname("hw.memsize", &mem, &n, NULL, 0) == 0 && n == 8 && mem > (1ll << 26));
  n = sizeof cpus;
  CHECK(byname("hw.logicalcpu", &cpus, &n, NULL, 0) == 0 && n == 4 && cpus >= 1);
  n = sizeof sse2;
#if defined(__x86_64__)
  CHECK(byname("hw.optional.sse2", &sse2, &n, NULL, 0) == 0 && sse2 == 1);
#else
  // On arm64 the answers are an Apple silicon Mac's to native code (hw.machine arm64, no hw.optional.sse2), as the Mac
  // edition's translated build gets them, from macOS's own sysctl: what the game is told is the same as the Mac's arm64
  // app is told. Its code only records them (the engine's description of the machine has three flags for MMX, SSE and
  // SSE2, set on an answer of 1; Wwise asks for SSE3 and SSSE3), and its translation runs any x86-64 code either way.
  errno = 0;
  CHECK(byname("hw.optional.sse2", &sse2, &n, NULL, 0) == -1 && errno == ENOENT);
#endif
  n = sizeof os;
  CHECK(byname("kern.ostype", os, &n, NULL, 0) == 0 && n == 7 && !strcmp(os, "Darwin"));
#if defined(__x86_64__)
  const char *arch = "x86_64";
#else
  const char *arch = "arm64";
#endif
  n = 0;
  CHECK(byname("hw.machine", NULL, &n, NULL, 0) == 0 && n == strlen(arch) + 1);  // the size alone
  n = sizeof machine;
  errno = 0;
  CHECK(byname("hw.machine", machine, &n, NULL, 0) == -1 && errno == ENOMEM && !memcmp(machine, arch, 2));
  errno = 0;
  CHECK(byname("hw.no.such.name", &mem, &n, NULL, 0) == -1 && errno == ENOENT);
  int mib[2] = {6, 15};  // CTL_HW, HW_CPU_FREQ: asked by the engine into four bytes
  n = sizeof hz32;
  CHECK(numbered(mib, 2, &hz32, &n, NULL, 0) == 0 && n == 4 && hz32 != 0);
}

void *_Znwm(size_t n);
void _ZdlPv(void *p);
extern const char _ZSt7nothrow;  // std::nothrow
void _ZdaPv(void *p);

// A block of up to 32 KiB comes back zeroed, as macOS's allocator gives one back: the one the host just dirtied and
// freed, which glibc hands out next, is zero through the layer. What realloc grows a block by is zero too.
static int zeroed(const unsigned char *p, size_t n) {
  for (size_t i = 0; i < n; i++)
    if (p[i]) return 0;
  return 1;
}

static void test_allocation(void) {
  void *(*game_malloc)(size_t) = FN(void *(*)(size_t), "_malloc");
  void *(*game_realloc)(void *, size_t) = FN(void *(*)(void *, size_t), "_realloc");
  void *(*game_new)(size_t) = FN(void *(*)(size_t), "__Znwm");
  void *(*game_new_array)(size_t) = FN(void *(*)(size_t), "__Znam");
  void *(*game_new_nothrow)(size_t, const void *) = FN(void *(*)(size_t, const void *), "__ZnwmRKSt9nothrow_t");
  CHECK(game_malloc && game_realloc && game_new && game_new_array && game_new_nothrow);
  if (!game_malloc || !game_realloc || !game_new || !game_new_array || !game_new_nothrow) return;
  for (size_t n = 8; n <= 32768; n *= 2) {
    unsigned char *p = malloc(n);
    memset(p, 0xab, n);
    free(p);
    unsigned char *q = game_malloc(n);
    CHECK(q && zeroed(q, n));
    free(q);
    p = _Znwm(n);
    memset(p, 0xab, n);
    _ZdlPv(p);
    q = game_new(n);
    CHECK(zeroed(q, n));
    _ZdlPv(q);
    q = game_new_array(n);
    CHECK(zeroed(q, n));
    _ZdaPv(q);
    p = _Znwm(n);
    memset(p, 0xab, n);
    _ZdlPv(p);
    q = game_new_nothrow(n, &_ZSt7nothrow);
    CHECK(q && zeroed(q, n));
    _ZdlPv(q);
  }
  CHECK(!game_new_nothrow((size_t)-1 / 2, &_ZSt7nothrow));  // no block: nothing thrown, nothing zeroed
  unsigned char *big = malloc(4000);
  memset(big, 0xab, 4000);
  free(big);
  unsigned char *r = malloc(24);  // the host's: its slack may hold anything
  memset(r, 1, 24);
  r = game_realloc(r, 4000);
  CHECK(r && r[0] == 1 && r[23] == 1 && zeroed(r + 24, 4000 - 24));
  free(r);
}

static void test_libc(void) {
  char buf[40];
  memset(buf, 'x', sizeof buf);
  FN(void (*)(void *, const void *, size_t), "_memset_pattern16")(buf, "0123456789abcdef", 20);
  CHECK(!memcmp(buf, "0123456789abcdef0123x", 21));
  // strncpy over itself, as the game's path tidying takes a "/./" out: copied first, then padded
  char *(*game_strncpy)(char *, const char *, size_t) = FN(char *(*)(char *, const char *, size_t), "_strncpy");
  char path[64] = "data/./assets/gameplay/tuner/target_icon.nif", *at = strstr(path, "/./");
  CHECK(game_strncpy(at, at + 2, strlen(at + 2) + 1) == at);
  CHECK(!strcmp(path, "data/assets/gameplay/tuner/target_icon.nif"));  // whole: glibc's own garbled such paths
  memset(buf, 'x', sizeof buf);
  game_strncpy(buf, "abc", 6);
  CHECK(!memcmp(buf, "abc\0\0\0x", 7));  // padded to n, and no further
  game_strncpy(buf, "abcdefgh", 4);
  CHECK(!memcmp(buf, "abcd\0\0x", 7));   // no NUL where the source is longer
  // memcpy over itself, as the game's wide string assign makes it: 452 bytes moved 448 bytes forward, as by memmove
  static unsigned char wide[904], want[904];
  for (int chk = 0; chk < 2; chk++) {
    for (int i = 0; i < 904; i++) wide[i] = (unsigned char)(i * 7 + 1);
    memcpy(want, wide, sizeof want);
    memmove(want + 448, want, 452);
    void *to = chk ? FN(void *(*)(void *, const void *, size_t, size_t), "___memcpy_chk")(wide + 448, wide, 452, 456)
                   : FN(void *(*)(void *, const void *, size_t), "_memcpy")(wide + 448, wide, 452);
    CHECK(to == wide + 448);
    CHECK(!memcmp(wide, want, sizeof want));  // the last 4 bytes too: glibc's arm64 memcpy writes the first 4 there
  }
  struct float2 { float sin, cos; };
  typedef struct float2 (*sincos_fn)(float);
  struct float2 sc = FN(sincos_fn, "___sincosf_stret")(0.0f);
  CHECK(sc.sin == 0.0f && sc.cos == 1.0f);
  CHECK(FN(double (*)(double), "___exp10")(3.0) == 1000.0 && FN(int (*)(void), "____mb_cur_max")() == 1);
  typedef int (*mbtowc_fn)(wchar_t *, const char *, size_t);
  typedef int (*wctomb_fn)(char *, wchar_t);
  for (int c = 0; c < 256; c++) {  // the C locale's characters are the bytes, all of them
    char one[2] = {(char)c, 'x'}, back[8] = {0};
    wchar_t w = -5;
    CHECK(FN(mbtowc_fn, "_mbtowc")(&w, one, 1) == (c != 0) && w == c);
    CHECK(FN(wctomb_fn, "_wctomb")(back, c) == 1 && (unsigned char)back[0] == c && !back[1]);
  }
  CHECK(FN(mbtowc_fn, "_mbtowc")(NULL, NULL, 0) == 0 && FN(mbtowc_fn, "_mbtowc")(NULL, "a", 0) == -1);
  CHECK(FN(wctomb_fn, "_wctomb")(NULL, 0x2019) == 0 && FN(wctomb_fn, "_wctomb")((char[8]){0}, 0x2019) == -1);
  CHECK(!strcmp(FN(char *(*)(int, const char *), "_setlocale")(0, ""), "C"));
  CHECK(!strcmp(FN(char *(*)(int), "_strerror")(35), strerror(EAGAIN)));   // Darwin's EAGAIN
  CHECK(!strcmp(FN(char *(*)(int), "_strerror")(60), strerror(ETIMEDOUT)));
  CHECK(!strcmp(FN(char *(*)(int), "_strerror")(5), strerror(EIO)));
  CHECK(strstr(FN(char *(*)(int), "_strerror")(86), "86") != NULL);        // EBADARCH: Darwin's alone
  CHECK(FN(int (*)(const char *), "_system")("true") == -1);
  errno = 0;
  CHECK(FN(int (*)(int, void *), "_tcgetattr")(0, buf) == -1 && errno == ENOTTY);
  // signals: Darwin's SIGBUS (10) is a fault, taken and not installed; SIGPIPE can be ignored; no handler is run
  CHECK(FN(void *(*)(int, void *), "_signal")(10, (void *)thread_body) == NULL);
  CHECK(FN(void *(*)(int, void *), "_signal")(13, (void *)1) == NULL);
  struct darwin_sigaction { void *handler; uint32_t mask; int flags; } act = {(void *)thread_body, 0, 0}, old = {(void *)1, 1, 1};
  CHECK(FN(int (*)(int, const void *, void *), "_sigaction")(30, &act, &old) == 0 && old.handler == NULL);
  CHECK(FN(void *(*)(int, void *), "_signal")(99, NULL) == (void *)-1);
}

// The network is refused, and nothing is opened.
static void test_net(void) {
  errno = 0;
  CHECK(FN(int (*)(int, int, int), "_socket")(2, 1, 0) == -1 && errno == EAFNOSUPPORT);
  CHECK(FN(void *(*)(const char *), "_gethostbyname")("localhost") == NULL);
  void *list = &list;
  CHECK(FN(int (*)(void **), "_getifaddrs")(&list) == 0 && list == NULL);
  CHECK(FN(int (*)(int, const void *, unsigned), "_connect")(3, &list, 16) == -1 && errno == EBADF);
}

static void test_files(void) {
  char dir[] = "/tmp/dw-layer-test-XXXXXX", path[256], buf[512];
  if (!mkdtemp(dir)) {
    CHECK(!"mkdtemp");
    return;
  }
  // a file under mixed-case names, asked for as the game asks: in lower case
  snprintf(path, sizeof path, "%s/Mixed Case", dir);
  CHECK(mkdir(path, 0700) == 0);
  snprintf(path, sizeof path, "%s/Mixed Case/Song.PSARC", dir);
  int (*open_)(const char *, int, ...) = FN(int (*)(const char *, int, ...), "_open");
  int fd = open_(path, 0x200 | 0x800 | 1, 0600);  // Darwin's O_CREAT | O_EXCL | O_WRONLY
  CHECK(fd >= 0 && write(fd, "hello", 5) == 5);
  CHECK(open_(path, 0x200 | 0x800 | 1, 0600) == -1 && errno == EEXIST);
  FN(int (*)(int), "_close")(fd);
  snprintf(path, sizeof path, "%s/mixed case/song.psarc", dir);
  CHECK(dw_path(path, buf, sizeof buf) == buf && strstr(buf, "/Mixed Case/Song.PSARC"));
  fd = open_(path, 0);
  char got[8] = "";
  CHECK(fd >= 0 && FN(ssize_t (*)(int, void *, size_t), "_read")(fd, got, 8) == 5 && !memcmp(got, "hello", 5));

  // Darwin's struct stat: the size at 96, the mode at 4
  unsigned char st[144];
  memset(st, 0xee, sizeof st);
  CHECK(FN(int (*)(const char *, void *), "_stat$INODE64")(path, st) == 0);
  CHECK(*(int64_t *)(st + 96) == 5 && (*(uint16_t *)(st + 4) & 0170000) == 0100000);
  memset(st, 0xee, sizeof st);
  CHECK(FN(int (*)(int, void *), "_fstat$INODE64")(fd, st) == 0 && *(int64_t *)(st + 96) == 5);
  CHECK(FN(int (*)(int, int, ...), "_fcntl")(fd, 3) == 0);       // F_GETFL: read only
  CHECK(FN(int (*)(int, int, ...), "_fcntl")(fd, 4, 0x4) == 0);  // F_SETFL, Darwin's O_NONBLOCK
  CHECK(FN(int (*)(int, int, ...), "_fcntl")(fd, 3) == 0x4);
  close(fd);
  FILE *f = FN(FILE *(*)(const char *, const char *), "_fopen")(path, "rb");
  CHECK(f != NULL);
  if (f) fclose(f);
  snprintf(path, sizeof path, "%s/mixed case/not there.txt", dir);
  CHECK(strstr(dw_path(path, buf, sizeof buf), "/Mixed Case/not there.txt") != NULL);  // the folder found, the file as written
  // two names that differ in case alone, made in either order: the first in byte order, whatever order the folder
  // lists them in
  for (int order = 0; order < 2; order++) {
    char a[96], b[96];
    snprintf(a, sizeof a, "%s/Mixed Case/%s", dir, order ? "Tone.xml" : "tone.XML");
    snprintf(b, sizeof b, "%s/Mixed Case/%s", dir, order ? "tone.XML" : "Tone.xml");
    CHECK(close(open(a, O_CREAT | O_WRONLY, 0600)) == 0 && close(open(b, O_CREAT | O_WRONLY, 0600)) == 0);
    snprintf(path, sizeof path, "%s/mixed case/TONE.xml", dir);
    CHECK(strstr(dw_path(path, buf, sizeof buf), "/Mixed Case/Tone.xml") != NULL);
    CHECK(unlink(a) == 0 && unlink(b) == 0);
  }

  // Darwin's struct dirent: the name's length at 18, the type at 20, the name at 21
  snprintf(path, sizeof path, "%s/MIXED CASE", dir);
  void *d = FN(void *(*)(const char *), "_opendir$INODE64")(path);
  CHECK(d != NULL);
  int found = 0;
  for (unsigned char *e; d && (e = FN(void *(*)(void *), "_readdir$INODE64")(d));)
    if (!strcmp((char *)e + 21, "Song.PSARC")) found += *(uint16_t *)(e + 18) == 10 && e[20] == 8;  // DT_REG
  CHECK(found == 1);
  if (d) CHECK(FN(int (*)(void *), "_closedir")(d) == 0);

  struct darwin_timeval { int64_t sec; int32_t usec; } quick = {0, 1000};
  CHECK(FN(int (*)(int, void *, void *, void *, const void *), "_select$1050")(0, NULL, NULL, NULL, &quick) == 0);

  // the calls that change a folder, with the names in another case than on disk
  int (*mkdir_)(const char *, unsigned) = FN(int (*)(const char *, unsigned), "_mkdir");
  int (*rename_)(const char *, const char *) = FN(int (*)(const char *, const char *), "_rename");
  int (*unlink_)(const char *) = FN(int (*)(const char *), "_unlink");
  int (*remove_)(const char *) = FN(int (*)(const char *), "_remove");
  int (*chdir_)(const char *) = FN(int (*)(const char *), "_chdir");
  CHECK(mkdir_ && rename_ && unlink_ && remove_ && chdir_);
  char other[256];
  struct stat hs;
  snprintf(path, sizeof path, "%s/MIXED CASE", dir);
  CHECK(mkdir_(path, 0700) == -1 && errno == EEXIST);  // the folder there in another case
  snprintf(path, sizeof path, "%s/mixed case/Saves", dir);
  CHECK(mkdir_(path, 0700) == 0);  // a new folder in the one found, its name as written
  snprintf(path, sizeof path, "%s/Mixed Case/Saves", dir);
  CHECK(stat(path, &hs) == 0 && S_ISDIR(hs.st_mode) && (hs.st_mode & 0777) == 0700);
  snprintf(path, sizeof path, "%s/mixed case", dir);
  CHECK(stat(path, &hs) == -1);  // and no second folder beside the first
  snprintf(path, sizeof path, "%s/mixed case/SAVES", dir);
  CHECK(mkdir_(path, 0700) == -1 && errno == EEXIST);
  snprintf(path, sizeof path, "%s/mixed case/song.psarc", dir);
  snprintf(other, sizeof other, "%s/MIXED CASE/saves/Profile.tmp", dir);
  CHECK(rename_(path, other) == 0);  // the old name found, the new one in the folder found for it
  snprintf(path, sizeof path, "%s/Mixed Case/Saves/Profile.tmp", dir);
  CHECK(stat(path, &hs) == 0 && hs.st_size == 5);
  snprintf(path, sizeof path, "%s/Mixed Case/Saves/profile", dir);
  fd = open(path, O_CREAT | O_WRONLY, 0600);
  CHECK(fd >= 0);
  if (fd >= 0) close(fd);
  snprintf(path, sizeof path, "%s/mixed case/saves/profile.TMP", dir);
  snprintf(other, sizeof other, "%s/mixed case/saves/PROFILE", dir);
  CHECK(rename_(path, other) == 0);  // a new name there in another case: that one replaced, as on the Mac
  snprintf(path, sizeof path, "%s/Mixed Case/Saves/profile", dir);
  CHECK(stat(path, &hs) == 0 && hs.st_size == 5);
  snprintf(path, sizeof path, "%s/Mixed Case/Saves/PROFILE", dir);
  CHECK(stat(path, &hs) == -1);
  snprintf(path, sizeof path, "%s/mixed case/saves/nothing", dir);
  CHECK(rename_(path, other) == -1 && errno == ENOENT);
  char was[PATH_MAX];
  CHECK(getcwd(was, sizeof was) != NULL);
  CHECK(chdir_(dir) == 0 && chdir_("MIXED CASE/SAVES") == 0 && stat("profile", &hs) == 0);  // a relative path too
  CHECK(chdir(was) == 0);
  snprintf(path, sizeof path, "%s/MIXED CASE/SAVES/Profile", dir);
  CHECK(unlink_(path) == 0 && unlink_(path) == -1 && errno == ENOENT);
  snprintf(path, sizeof path, "%s/Mixed Case/Saves/x", dir);
  fd = open(path, O_CREAT | O_WRONLY, 0600);
  if (fd >= 0) close(fd);
  snprintf(path, sizeof path, "%s/mixed case/saves/X", dir);
  CHECK(remove_(path) == 0);                                  // a file
  snprintf(path, sizeof path, "%s/mixed case/saves", dir);
  CHECK(remove_(path) == 0 && remove_(path) == -1 && errno == ENOENT);  // an empty folder
  snprintf(path, sizeof path, "%s/Mixed Case", dir);
  CHECK(rmdir(path) == 0);  // all of it gone: nothing was made beside it in another case
  CHECK(rmdir(dir) == 0);
}

// CoreFoundation: the image's constant strings are {class, flags, characters, length} compiled into it.
static void test_cf(void) {
  struct constant { void *isa; uint64_t flags; const void *chars; long length; };
  struct constant hello = {dw_data("___CFConstantStringClassReference"), 0x7c8, "Hello", 5};
  static const uint16_t wide[] = {'H', 'e', 'l', 'l', 'o', 0x20ac};  // and a euro sign
  struct constant hello_wide = {hello.isa, 0x7d0, wide, 6};
  long (*length)(const void *) = FN(long (*)(const void *), "_CFStringGetLength");
  unsigned char (*cstring)(const void *, char *, long, uint32_t) = FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString");
  long (*compare)(const void *, const void *, unsigned long) = FN(long (*)(const void *, const void *, unsigned long), "_CFStringCompare");
  void (*release)(void *) = FN(void (*)(void *), "_CFRelease");
  char buf[64];
  CHECK(length(&hello) == 5 && length(&hello_wide) == 6);
  CHECK(cstring(&hello, buf, sizeof buf, 0x08000100) && !strcmp(buf, "Hello"));
  CHECK(cstring(&hello_wide, buf, sizeof buf, 0x08000100) && !strcmp(buf, "Hello\xe2\x82\xac"));
  CHECK(!cstring(&hello_wide, buf, sizeof buf, 0x600));  // the euro sign is no ASCII
  CHECK(!cstring(&hello, buf, 3, 0x08000100));           // no room
  CHECK(FN(const char *(*)(const void *, uint32_t), "_CFStringGetCStringPtr")(&hello, 0x600) == (const char *)hello.chars);
  CHECK(FN(const char *(*)(const void *, uint32_t), "_CFStringGetCStringPtr")(&hello_wide, 0x600) == NULL);
  release(&hello);  // the image's own: nothing happens
  CHECK(hello.length == 5);

  // Wwise's conversion: four-byte characters in, UTF-8 out
  static const uint32_t utf32[] = {'A', 0xe9, 0x1f3b8};
  void *made = FN(void *(*)(void *, const void *, long, uint32_t, unsigned char), "_CFStringCreateWithBytes")(NULL, utf32, 12, 0x1c000100, 0);
  CHECK(made && length(made) == 4);  // the guitar is two UTF-16 units
  CHECK(cstring(made, buf, sizeof buf, 0x08000100) && !strcmp(buf, "A\xc3\xa9\xf0\x9f\x8e\xb8"));
  struct range { long location, length; } all = {0, 4};
  long used = 0;
  uint32_t back[4] = {0};
  long (*bytes)(const void *, struct range, uint32_t, uint8_t, unsigned char, void *, long, long *) =
      FN(long (*)(const void *, struct range, uint32_t, uint8_t, unsigned char, void *, long, long *), "_CFStringGetBytes");
  CHECK(bytes(made, all, 0x1c000100, 0, 0, back, sizeof back, &used) == 4 && used == 12 && !memcmp(back, utf32, 12));
  CHECK(bytes(made, all, 0x08000100, 0, 0, NULL, 0, &used) == 4 && used == 7);  // the size alone
  CHECK(bytes(made, all, 0x600, '?', 0, buf, sizeof buf, &used) == 4 && used == 3 && !memcmp(buf, "A??", 3));
  void *same = FN(void *(*)(void *, const void *, long, uint32_t, unsigned char), "_CFStringCreateWithBytes")(NULL, "hello", 5, 0x08000100, 0);
  CHECK(compare(&hello, same, 0) == -1 && compare(&hello, same, 1) == 0 && compare(same, &hello_wide, 1) == -1);
  release(made);
  release(same);
  // an input's name, which the game reads in the system's encoding (Mac Roman): whole, in ASCII, letters without accents
  static const char microphone[] = "R\xc3\x98" "DE \xc5\x81\xc3\xb3" "d\xc5\xba, Zo\xc3\xab\xe2\x80\x99s \xe9\xba\xa6 \xf0\x9f\x8e\xb8";
  made = FN(void *(*)(void *, const void *, long, uint32_t, unsigned char), "_CFStringCreateWithBytes")(NULL, microphone, sizeof microphone - 1, 0x08000100, 0);
  const uint32_t system_encoding = FN(uint32_t (*)(void), "_CFStringGetSystemEncoding")();
  CHECK(cstring(made, buf, sizeof buf, system_encoding) && !strcmp(buf, "RODE Lodz, Zoe's ? ?"));
  CHECK(!cstring(made, buf, sizeof buf, 0x600));
  release(made);

  void *uuid = FN(void *(*)(void *, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t,
                            uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t), "_CFUUIDCreateWithBytes")(
      NULL, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef, 0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe);
  void *text = FN(void *(*)(void *, const void *), "_CFUUIDCreateString")(NULL, uuid);
  CHECK(cstring(text, buf, sizeof buf, 0x600) && !strcmp(buf, "01234567-89AB-CDEF-1032-547698BADCFE"));
  release(text);
  release(uuid);

  void *locale = FN(void *(*)(void), "_CFLocaleCopyCurrent")();
  const void *country = FN(const void *(*)(const void *, const void *), "_CFLocaleGetValue")(locale, *(void **)dw_data("_kCFLocaleCountryCode"));
  CHECK(cstring(country, buf, sizeof buf, 0x600) && !strcmp(buf, "US"));
  release(locale);
  CHECK(FN(double (*)(void), "_CFAbsoluteTimeGetCurrent")() > 7.8e8);  // after 2025
}

// The display's modes as the renderer lists them, and IOKit's empty answer.
static void test_display(void) {
  const int modes[][2] = {{1280, 720}, {2560, 1440}};
  dw_display_set_modes(modes, 2);
  unsigned display = FN(unsigned (*)(void), "_CGMainDisplayID")();
  CHECK(FN(unsigned (*)(unsigned), "_CGDisplayIDToOpenGLDisplayMask")(display) == 1);
  void *list = FN(void *(*)(unsigned, const void *), "_CGDisplayCopyAllDisplayModes")(display, NULL);
  CHECK(FN(long (*)(const void *), "_CFArrayGetCount")(list) == 2);
  const void *mode = FN(const void *(*)(const void *, long), "_CFArrayGetValueAtIndex")(list, 1);
  CHECK(FN(size_t (*)(const void *), "_CGDisplayModeGetWidth")(mode) == 2560 && FN(size_t (*)(const void *), "_CGDisplayModeGetHeight")(mode) == 1440);
  CHECK(FN(const void *(*)(const void *, long), "_CFArrayGetValueAtIndex")(list, 2) == NULL);
  void *encoding = FN(void *(*)(const void *), "_CGDisplayModeCopyPixelEncoding")(mode);
  char buf[40];
  CHECK(FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(encoding, buf, sizeof buf, 0x600) &&
        !strcmp(buf, "--------RRRRRRRRGGGGGGGGBBBBBBBB"));
  FN(void (*)(void *), "_CFRelease")(encoding);
  FN(void (*)(void *), "_CFRelease")(list);

  unsigned iterator = 7;
  void *matching = FN(void *(*)(const char *), "_IOServiceMatching")("IOEthernetInterface");
  CHECK(matching && FN(int (*)(unsigned, void *, unsigned *), "_IOServiceGetMatchingServices")(0, matching, &iterator) == 0);
  CHECK(iterator == 0 && FN(unsigned (*)(unsigned), "_IOIteratorNext")(iterator) == 0);
}

// The audio devices and the graph, silent: the game's callback is called on the clock with buffers in its format.
static int g_render_calls, g_render_shape_ok;

static int render(void *ref, uint32_t *flags, const void *when, uint32_t bus, uint32_t frames, void *data) {
  struct list { uint32_t count; struct { uint32_t channels, bytes; void *data; } buffers[2]; } *l = data;
  (void)flags, (void)when;
  g_render_shape_ok = ref == &g_render_calls && bus == 0 && frames == 256 && l->count == 2 && l->buffers[0].channels == 1 &&
                      l->buffers[0].bytes == 256 * 4 && l->buffers[1].data != NULL && l->buffers[1].data != l->buffers[0].data;
  __atomic_add_fetch(&g_render_calls, 1, __ATOMIC_SEQ_CST);
  return 0;
}

// A backend in the layer's place of the silent clock: it is started with the graph and given the function that
// fetches the game's sound, as two channels.
static dw_audio_render g_backend_render;
static void *g_backend_ctx;
static int g_backend_started, g_backend_stopped;

static int backend_start(double rate, uint32_t frames, dw_audio_render render, void *ctx) {
  g_backend_render = render, g_backend_ctx = ctx;
  g_backend_started += rate == 48000.0 && frames == 256;
  return 0;
}
static void backend_stop(void) { g_backend_stopped++; }

// The game's callback, filling the buffer of each channel: 0.25 on the left, -0.5 on the right.
static int render_tone(void *ref, uint32_t *flags, const void *when, uint32_t bus, uint32_t frames, void *data) {
  struct list { uint32_t count; struct { uint32_t channels, bytes; void *data; } buffers[2]; } *l = data;
  (void)ref, (void)flags, (void)when, (void)bus;
  for (uint32_t i = 0; i < frames; i++) ((float *)l->buffers[0].data)[i] = 0.25f, ((float *)l->buffers[1].data)[i] = -0.5f;
  return 0;
}

// A backend with one input, as PipeWire lists the Real Tone Cable.
static dw_audio_capture g_capture;
static void *g_capture_ctx;
static uint32_t g_capture_frames;
static int g_capture_stopped;

static int g_only_cable;       // the other devices pulled out
static unsigned g_changes;     // what the backend says of that: a count that goes up
static unsigned g_changes_read;  // the count as the layer last read it
static unsigned backend_changes(void) {
  unsigned n = __atomic_load_n(&g_changes, __ATOMIC_RELAXED);
  __atomic_store_n(&g_changes_read, n, __ATOMIC_RELAXED);
  return n;
}

static int backend_inputs(dw_audio_input *list, int max) {
  if (max < 1) return 0;
  memset(&list[0], 0, sizeof list[0]);
  strcpy(list[0].name, "Rocksmith USB Guitar Adapter");
  strcpy(list[0].maker, "Hercules");
  strcpy(list[0].uid, "alsa_input.test-cable");
  strcpy(list[0].model, "Rocksmith USB Guitar Adapter:12BA:00FF");
  list[0].channels = 1, list[0].usb = 1, list[0].card = 2;
  if (max < 2 || g_only_cable) return 1;
  memset(&list[1], 0, sizeof list[1]);
  strcpy(list[1].name, "An Interface");
  strcpy(list[1].uid, "alsa_input.test-interface");
  list[1].channels = 1, list[1].usb = 1, list[1].card = 3;  // (it records and does not play: a microphone)
  if (max < 3) return 2;
  memset(&list[2], 0, sizeof list[2]);
  strcpy(list[2].name, "HX Stomp");  // an audio interface of eight channels
  strcpy(list[2].uid, "alsa_input.test-stomp");
  list[2].channels = 8, list[2].usb = 1, list[2].card = 4, list[2].outputs = 1;
  return 3;
}
static void *backend_capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx) {
  if (strncmp(input->uid, "alsa_input.test-", 16) || rate != 48000.0) return NULL;
  g_capture = capture, g_capture_ctx = ctx, g_capture_frames = frames;
  return &g_capture;
}
static void backend_capture_stop(void *handle) { g_capture_stopped += handle == &g_capture; }

// The cable's own level control, as its hardware has it; the other input has none.
static float g_hardware_level = 1.0f;  // where Linux leaves the cable: its control's top
static int backend_level_get(const dw_audio_input *input, float *level) {
  if (!strstr(input->name, "Rocksmith USB")) return 0;
  *level = g_hardware_level;
  return 1;
}
static int backend_level_set(const dw_audio_input *input, float level) {
  if (!strstr(input->name, "Rocksmith USB")) return 0;
  g_hardware_level = level;
  return 1;
}

// The game's I/O procedure on an input device: the input as a list of one buffer, no output.
static int g_io_calls;
static float g_io_first, g_io_last;
static int io_proc(uint32_t device, const void *now, const void *input, const void *input_time, void *output, const void *output_time, void *client) {
  const struct { uint32_t count; struct { uint32_t channels, bytes; void *data; } buffer; } *in = input, *out = output;
  (void)now, (void)input_time, (void)output_time;
  if (client == &g_io_calls && device != 0 && in->count == 1 && in->buffer.channels == 1 && in->buffer.bytes == 64 * 4 && out->count == 0) {
    g_io_first = ((const float *)in->buffer.data)[0], g_io_last = ((const float *)in->buffer.data)[63];
    g_io_calls++;
  }
  return 0;
}

// The game's listener for its device list: the system object, one address, the list's.
static int g_told;
static int devices_changed(uint32_t object, uint32_t count, const void *addresses, void *client) {
  const uint32_t *a = addresses;
  if (object == 1 && count == 1 && a[0] == ((uint32_t)'d' << 24 | 'e' << 16 | 'v' << 8 | '#') && client == &g_told)
    __atomic_add_fetch(&g_told, 1, __ATOMIC_RELAXED);
  return 0;
}

static void test_audio_input(void) {
  struct address { uint32_t selector, scope, element; };
#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
  static const dw_audio_backend backend = {.name = "test", .start = backend_start, .stop = backend_stop, .inputs = backend_inputs,
                                           .capture_start = backend_capture_start, .capture_stop = backend_capture_stop,
                                           .level_get = backend_level_get, .level_set = backend_level_set, .changes = backend_changes};
  dw_audio_set_backend(&backend);
  int (*get)(uint32_t, const struct address *, uint32_t, const void *, uint32_t *, void *) =
      FN(int (*)(uint32_t, const struct address *, uint32_t, const void *, uint32_t *, void *), "_AudioObjectGetPropertyData");
  int (*set)(uint32_t, const struct address *, uint32_t, const void *, uint32_t, const void *) =
      FN(int (*)(uint32_t, const struct address *, uint32_t, const void *, uint32_t, const void *), "_AudioObjectSetPropertyData");
  struct address devices = {CC('d', 'e', 'v', '#'), CC('g', 'l', 'o', 'b'), 0}, in_device = {CC('d', 'I', 'n', ' '), CC('g', 'l', 'o', 'b'), 0};
  uint32_t list[16], size = 0, cable = 0;
  // RS Re-ARMed's folder, for the guitar input's settings file and the mark that calibration has run
  char home[] = "/tmp/rs-layer-test-XXXXXX";
  CHECK(mkdtemp(home) != NULL);
  setenv("RS_NATIVE_HOME", home, 1);
  // The list: the cable, each of the interface's eight channels as an input of its own, the microphone; then the
  // output. Ten inputs, as the game's list holds ten.
  CHECK(FN(int (*)(uint32_t, const struct address *, uint32_t, const void *, uint32_t *), "_AudioObjectGetPropertyDataSize")(1, &devices, 0, NULL, &size) == 0 && size == 44);
  size = sizeof list;
  CHECK(get(1, &devices, 0, NULL, &size, list) == 0 && size == 44);
  // The output's buffer is the game's own, or RS_AUDIO_FRAMES while that is set (within 32 and 4096; 0: the game's).
  struct address out_buffer = {CC('f', 's', 'i', 'z'), CC('o', 'u', 't', 'p'), 0};
  uint32_t own = 0, chosen = 0;
  size = 4;
  CHECK(get(list[10], &out_buffer, 0, NULL, &size, &own) == 0 && own >= 16 && own <= 4096);
  setenv("RS_AUDIO_FRAMES", "128", 1);
  size = 4;
  CHECK(get(list[10], &out_buffer, 0, NULL, &size, &chosen) == 0 && chosen == 128);
  setenv("RS_AUDIO_FRAMES", "8", 1);
  size = 4;
  CHECK(get(list[10], &out_buffer, 0, NULL, &size, &chosen) == 0 && chosen == 32);
  setenv("RS_AUDIO_FRAMES", "0", 1);
  size = 4;
  CHECK(get(list[10], &out_buffer, 0, NULL, &size, &chosen) == 0 && chosen == own);
  unsetenv("RS_AUDIO_FRAMES");
  size = 4;
  CHECK(get(1, &in_device, 0, NULL, &size, &cable) == 0 && cable == list[0] && cable != 0);
  struct address name = {CC('l', 'n', 'a', 'm'), CC('i', 'n', 'p', 't'), 0}, maker = {CC('l', 'm', 'a', 'k'), CC('i', 'n', 'p', 't'), 0};
  struct address in_layout = {CC('s', 'l', 'a', 'y'), CC('i', 'n', 'p', 't'), 0}, out_layout = {CC('s', 'l', 'a', 'y'), CC('o', 'u', 't', 'p'), 0};
  struct address format = {CC('s', 'f', 'm', 't'), CC('i', 'n', 'p', 't'), 0}, buffer = {CC('f', 's', 'i', 'z'), CC('i', 'n', 'p', 't'), 0};
  struct address level = {CC('v', 'o', 'l', 'm'), CC('i', 'n', 'p', 't'), 0}, transport = {CC('t', 'r', 'a', 'n'), CC('g', 'l', 'o', 'b'), 0};
  void *string = NULL;
  char text[64];
  size = sizeof string;
  CHECK(get(cable, &name, 0, NULL, &size, &string) == 0 && string);
  CHECK(FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(string, text, sizeof text, 0x600) && strstr(text, "Rocksmith USB"));
  FN(void (*)(void *), "_CFRelease")(string);
  size = sizeof string;
  CHECK(get(cable, &maker, 0, NULL, &size, &string) == 0 && string);
  CHECK(FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(string, text, sizeof text, 0x600) && !strcmp(text, "Hercules"));
  FN(void (*)(void *), "_CFRelease")(string);
  struct { uint32_t count, pad, channels, bytes; void *data; } channels = {9, 9, 9, 9, NULL};  // a count, then the buffer at 8
  size = sizeof channels;
  CHECK(get(cable, &in_layout, 0, NULL, &size, &channels) == 0 && channels.count == 1 && channels.channels == 1);
  size = sizeof channels;
  CHECK(get(cable, &out_layout, 0, NULL, &size, &channels) == 0 && channels.count == 0);  // an input alone
  struct { double rate; uint32_t id, flags, bpp, fpp, bpf, ch, bits, reserved; } f;
  size = sizeof f;
  CHECK(get(cable, &format, 0, NULL, &size, &f) == 0 && f.rate == 48000.0 && f.ch == 1 && f.bits == 32 && (f.flags & 1) && f.bpf == 4);
  uint32_t tran = 0, frames = 64;
  size = 4;
  CHECK(get(cable, &transport, 0, NULL, &size, &tran) == 0 && tran == CC('u', 's', 'b', ' '));
  CHECK(set(cable, &buffer, 0, NULL, 4, &frames) == 0);
  // the cable's level is its hardware's control: read from it (Linux leaves it at the top), and set on it
  float volume = 0.375f, read_back = 0;
  size = 4;
  CHECK(get(cable, &level, 0, NULL, &size, &read_back) == 0 && read_back == 1.0f);
  CHECK(set(cable, &level, 0, NULL, 4, &volume) == 0 && g_hardware_level == 0.375f);
  CHECK(get(cable, &level, 0, NULL, &size, &read_back) == 0 && read_back == 0.375f);

  // the shared audio policy's calls (rs_audio_host.h), as the Learn & Play edition's audio layer makes them: the same
  // devices, answered by the layer
  char dev_name[128];
  rs_audio_dev_name(cable, dev_name, sizeof dev_name);
  CHECK(strstr(dev_name, "Rocksmith USB Guitar Adapter") != NULL);
  rs_audio_dev_name(0x999, dev_name, sizeof dev_name);
  CHECK(!strcmp(dev_name, "?"));
  CHECK(rs_audio_is_cable(cable) && !rs_audio_is_cable(list[9]) && !rs_audio_is_cable(list[10]));
  CHECK(rs_audio_has_input(cable) && !rs_audio_has_output(cable) && !rs_audio_has_input(list[10]) && rs_audio_has_output(list[10]));
  CHECK(rs_audio_channels(cable, kAudioObjectPropertyScopeInput) == 1 && rs_audio_channels(cable, CC('o', 'u', 't', 'p')) == 0);
  CHECK(rs_audio_channels(list[1], kAudioObjectPropertyScopeInput) == 1);  // a channel of the interface: one
  CHECK(rs_audio_channels(list[10], CC('o', 'u', 't', 'p')) == 2 && rs_audio_channels(list[10], kAudioObjectPropertyScopeInput) == 0);
  double nominal = 0;
  CHECK(rs_audio_dev_get(cable, CC('n', 's', 'r', 't'), &nominal, sizeof nominal) && nominal == 48000.0);
  CHECK(!rs_audio_dev_get(cable, CC('n', 's', 'r', 't'), &nominal, 4));  // not of that size
  // a device's buffer as the Mac's policy sets it: an input's at most 128 frames, the output's at most the cap
  CHECK(rs_audio_set_device_buffer(cable, 256, "test") == 128);
  CHECK(rs_audio_set_device_buffer(cable, 64, "test") == 64);  // (the 64 frames the capture below is to start with)
  CHECK(rs_audio_set_device_buffer(list[10], 512, "test") == 256);
  CHECK(rs_audio_set_device_buffer(list[10], 64, "test") == 64);
  setenv("RS_AUDIO_FRAMES", "8", 1);
  CHECK(rs_audio_set_device_buffer(list[10], 512, "test") == 32);  // 32 frames at least
  setenv("RS_AUDIO_FRAMES", "1024", 1);
  CHECK(rs_audio_set_device_buffer(list[10], 256, "test") == 256);  // (the output keeps to its cap)
  unsetenv("RS_AUDIO_FRAMES");
  CHECK(rs_audio_frames_wanted(77) == 77);
  CHECK(rs_audio_set_device_buffer(list[10], 4096, "test") == 256);  // (the layer's own again)
  rs_audio_make_realtime(128, 48000, "test");  // (no way, with this backend: said in the log)
  rs_audio_workgroup wg = {.joined = 1};
  rs_audio_wg_join(&wg, cable, "test");
  CHECK(!wg.joined);
  rs_audio_wg_leave(&wg);

  // the guitar's input: a procedure made on the device, started, and called with what the backend captures
  void *proc_id = NULL;
  CHECK(FN(int (*)(uint32_t, void *, void *, void **), "_AudioDeviceCreateIOProcID")(cable, (void *)io_proc, &g_io_calls, &proc_id) == 0 && proc_id);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(cable, proc_id) == 0 && g_capture && g_capture_frames == 64);
  float samples[64];
  for (int i = 0; i < 64; i++) samples[i] = (float)i / 64.0f;
  if (g_capture) g_capture(g_capture_ctx, samples, 64);
  CHECK(g_io_calls == 1 && g_io_first == 0.0f && g_io_last == 63.0f / 64.0f);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStop")(cable, proc_id) == 0 && g_capture_stopped == 1);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceDestroyIOProcID")(cable, proc_id) == 0);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(0x999, proc_id) == (int)CC('!', 'd', 'e', 'v'));  // no such device

  // another input has no control the game may move: its level is a gain on the samples, unity at 0.375 and
  // +24 dB at 1, once calibration has run with it (a run of level changes on one input; a level saved before
  // then meant nothing, and the input is at unity)
  uint32_t other = list[9];
  volume = 1.0f;
  CHECK(set(other, &level, 0, NULL, 4, &volume) == 0 && g_hardware_level == 0.375f);  // the cable's is not touched
  size = 4;
  CHECK(get(other, &level, 0, NULL, &size, &read_back) == 0 && read_back == 1.0f);
  g_io_calls = 0;
  CHECK(set(other, &buffer, 0, NULL, 4, &frames) == 0);
  CHECK(FN(int (*)(uint32_t, void *, void *, void **), "_AudioDeviceCreateIOProcID")(other, (void *)io_proc, &g_io_calls, &proc_id) == 0);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(other, proc_id) == 0);
  for (int i = 0; i < 64; i++) samples[i] = 0.01f;
  if (g_capture) g_capture(g_capture_ctx, samples, 64);
  CHECK(g_io_calls == 1 && g_io_first == 0.01f);  // not calibrated yet: unity
  for (int step = 0; step < 6; step++) {  // calibration: the level raised in small steps
    volume = 0.4f + 0.1f * (float)step;
    CHECK(set(other, &level, 0, NULL, 4, &volume) == 0);
  }
  volume = 1.0f;
  CHECK(set(other, &level, 0, NULL, 4, &volume) == 0);
  if (g_capture) g_capture(g_capture_ctx, samples, 64);
  CHECK(g_io_calls == 2 && fabsf(g_io_first - 0.01f * 15.8489f) < 1e-4f);  // +24 dB
  for (int i = 0; i < 64; i++) samples[i] = 0.5f;
  if (g_capture) g_capture(g_capture_ctx, samples, 64);
  CHECK(g_io_calls == 3 && g_io_first == 1.0f);  // kept within -1 and 1, as a converter keeps a sample
  for (int i = 0; i < 64; i++) samples[i] = 0.01f;
  volume = 0.375f;
  CHECK(set(other, &level, 0, NULL, 4, &volume) == 0);
  if (g_capture) g_capture(g_capture_ctx, samples, 64);
  CHECK(g_io_calls == 4 && g_io_first == 0.01f);  // unity
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStop")(other, proc_id) == 0);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceDestroyIOProcID")(other, proc_id) == 0);

  // the interface's channels: each an input of one channel, named for it, that hears that channel alone
  uint32_t fifth = list[5];
  size = sizeof string;
  CHECK(get(list[1], &name, 0, NULL, &size, &string) == 0 && string);
  CHECK(FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(string, text, sizeof text, 0x600) && !strcmp(text, "HX Stomp channel 1"));
  FN(void (*)(void *), "_CFRelease")(string);
  size = sizeof string;
  CHECK(get(fifth, &name, 0, NULL, &size, &string) == 0 && string);
  CHECK(FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(string, text, sizeof text, 0x600) && !strcmp(text, "HX Stomp channel 5"));
  FN(void (*)(void *), "_CFRelease")(string);
  size = sizeof channels;
  CHECK(get(fifth, &in_layout, 0, NULL, &size, &channels) == 0 && channels.count == 1 && channels.channels == 1);
  static float wide[64 * 8];
  for (int i = 0; i < 64; i++)
    for (int c = 0; c < 8; c++) wide[i * 8 + c] = (float)(c + 1) / 10.0f;
  g_io_calls = 0;
  CHECK(set(fifth, &buffer, 0, NULL, 4, &frames) == 0);
  CHECK(FN(int (*)(uint32_t, void *, void *, void **), "_AudioDeviceCreateIOProcID")(fifth, (void *)io_proc, &g_io_calls, &proc_id) == 0);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(fifth, proc_id) == 0);
  if (g_capture) g_capture(g_capture_ctx, wide, 64);
  CHECK(g_io_calls == 1 && g_io_first == 0.5f && g_io_last == 0.5f);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStop")(fifth, proc_id) == 0);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceDestroyIOProcID")(fifth, proc_id) == 0);

  // the settings file names the interface's channel and a gain: one entry, of that channel, 6 dB up
  char settings_path[256];
  snprintf(settings_path, sizeof settings_path, "%s/guitar-input.ini", getenv("RS_NATIVE_HOME"));
  FILE *settings_file = fopen(settings_path, "w");
  CHECK(settings_file != NULL);
  if (settings_file) {
    fputs("[ hx stomp ]\nChannel=3\nGainDb=6\n", settings_file);
    fclose(settings_file);
  }
  setenv("RS_AUDIO_INPUT_FILE", settings_path, 1);
  size = sizeof list;
  CHECK(get(1, &devices, 0, NULL, &size, list) == 0 && size == 16);  // the cable, the interface, the microphone; the output
  size = sizeof string;
  CHECK(get(list[1], &name, 0, NULL, &size, &string) == 0 && string);
  CHECK(FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(string, text, sizeof text, 0x600) && !strcmp(text, "HX Stomp"));
  FN(void (*)(void *), "_CFRelease")(string);
  g_io_calls = 0;
  CHECK(set(list[1], &buffer, 0, NULL, 4, &frames) == 0);
  CHECK(FN(int (*)(uint32_t, void *, void *, void **), "_AudioDeviceCreateIOProcID")(list[1], (void *)io_proc, &g_io_calls, &proc_id) == 0);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(list[1], proc_id) == 0);
  if (g_capture) g_capture(g_capture_ctx, wide, 64);
  CHECK(g_io_calls == 1 && fabsf(g_io_first - 0.3f * 1.99526f) < 1e-4f);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStop")(list[1], proc_id) == 0);
  // a switch wins over the file, for every device; and with RS_AUDIO_INPUT=0 the devices are as they are
  setenv("RS_AUDIO_INPUT_CHANNEL", "2", 1);
  size = sizeof list;
  CHECK(get(1, &devices, 0, NULL, &size, list) == 0 && size == 16);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(list[1], proc_id) == 0);
  if (g_capture) g_capture(g_capture_ctx, wide, 64);
  CHECK(g_io_calls == 2 && fabsf(g_io_first - 0.2f * 1.99526f) < 1e-4f);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStop")(list[1], proc_id) == 0);
  unsetenv("RS_AUDIO_INPUT_CHANNEL");
  setenv("RS_AUDIO_INPUT", "0", 1);
  size = sizeof list;
  CHECK(get(1, &devices, 0, NULL, &size, list) == 0 && size == 16);
  size = sizeof channels;
  CHECK(get(list[2], &in_layout, 0, NULL, &size, &channels) == 0 && channels.count == 1 && channels.channels == 8);  // (the backend's order)
  unsetenv("RS_AUDIO_INPUT");
  unsetenv("RS_AUDIO_INPUT_FILE");
  remove(settings_path);
  // the game listens for changes of the device list: the interface and the microphone are pulled out while an
  // input of the interface runs. The game is told, on a thread of the layer's; the input's capture has ended; and
  // the list is the cable and the output.
  size = sizeof list;
  CHECK(get(1, &devices, 0, NULL, &size, list) == 0 && size == 44);
  int (*listen)(uint32_t, const struct address *, void *, void *) = FN(int (*)(uint32_t, const struct address *, void *, void *), "_AudioObjectAddPropertyListener");
  CHECK(listen(1, &devices, (void *)devices_changed, &g_told) == 0);
  CHECK(FN(int (*)(uint32_t, void *, void *, void **), "_AudioDeviceCreateIOProcID")(list[3], (void *)io_proc, &g_io_calls, &proc_id) == 0);
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(list[3], proc_id) == 0);
  int stopped_before = g_capture_stopped;
  g_only_cable = 1;
  __atomic_add_fetch(&g_changes, 1, __ATOMIC_RELAXED);
  for (int i = 0; i < 60 && !__atomic_load_n(&g_told, __ATOMIC_RELAXED); i++) usleep(100000);
  CHECK(__atomic_load_n(&g_told, __ATOMIC_RELAXED) == 1);
  CHECK(g_capture_stopped == stopped_before + 1);
  size = sizeof list;
  CHECK(get(1, &devices, 0, NULL, &size, list) == 0 && size == 8 && list[0] == cable);
  // its close by the game, as on a Mac: a stop and the procedure's end on a device gone answer no such device, the one
  // failure the game takes for done; then a start, of what is no device
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStop")(0x110 + 3, proc_id) == (int)CC('!', 'd', 'e', 'v'));
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceDestroyIOProcID")(0x110 + 3, proc_id) == (int)CC('!', 'd', 'e', 'v'));
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(0x110 + 3, proc_id) == (int)CC('!', 'd', 'e', 'v'));
  CHECK(FN(int (*)(uint32_t, const struct address *, void *, void *), "_AudioObjectRemovePropertyListener")(1, &devices, (void *)devices_changed, &g_told) == 0);
  g_only_cable = 0;
  char mark[256];
  snprintf(mark, sizeof mark, "%s/input-level-calibrated", home);
  CHECK(access(mark, F_OK) == 0);  // calibration was seen, and kept
  remove(mark);
  rmdir(home);
  unsetenv("RS_NATIVE_HOME");
  dw_audio_set_backend(NULL);
#undef CC
}

// The hand-over (dw_audio.c): a backend whose input comes apart from its output (hand_input, as PulseAudio's and
// ALSA's) has what it captures kept, and handed to the game's I/O procedure on the output's thread, a buffer for each
// buffer's worth the output asks for.
static int g_handed_calls, g_handed_started;
static void input_handed(int64_t arrived_ns) {  // (a start of the watch's comes on its thread: keep_started)
  __atomic_add_fetch(arrived_ns ? &g_handed_calls : &g_handed_started, 1, __ATOMIC_RELAXED);
}
static void capture_value(float value, int buffers) {  // BUFFERS of 64 frames, each sample VALUE
  float samples[64];
  for (int b = 0; b < buffers; b++) {
    for (int i = 0; i < 64; i++) samples[i] = value + 0.01f * (float)b;
    if (g_capture) g_capture(g_capture_ctx, samples, 64);
  }
}
static void test_audio_handed(void) {
  struct address { uint32_t selector, scope, element; };
#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
  static const dw_audio_backend backend = {.name = "test", .start = backend_start, .stop = backend_stop, .inputs = backend_inputs,
                                           .capture_start = backend_capture_start, .capture_stop = backend_capture_stop,
                                           .level_get = backend_level_get, .level_set = backend_level_set, .hand_input = 1};
  char home[] = "/tmp/rs-layer-test-XXXXXX";
  CHECK(mkdtemp(home) != NULL);
  setenv("RS_NATIVE_HOME", home, 1);
  dw_audio_set_backend(&backend);
  dw_audio_input_handed = input_handed;
  g_only_cable = 1;
  int (*get)(uint32_t, const struct address *, uint32_t, const void *, uint32_t *, void *) =
      FN(int (*)(uint32_t, const struct address *, uint32_t, const void *, uint32_t *, void *), "_AudioObjectGetPropertyData");
  int (*set)(uint32_t, const struct address *, uint32_t, const void *, uint32_t, const void *) =
      FN(int (*)(uint32_t, const struct address *, uint32_t, const void *, uint32_t, const void *), "_AudioObjectSetPropertyData");
  int (*start)(uint32_t, void *) = FN(int (*)(uint32_t, void *), "_AudioDeviceStart");
  int (*stop)(uint32_t, void *) = FN(int (*)(uint32_t, void *), "_AudioDeviceStop");
  struct address in_device = {CC('d', 'I', 'n', ' '), CC('g', 'l', 'o', 'b'), 0}, buffer = {CC('f', 's', 'i', 'z'), CC('i', 'n', 'p', 't'), 0};
  uint32_t cable = 0, size = 4, frames = 64;
  CHECK(get(1, &in_device, 0, NULL, &size, &cable) == 0 && cable != 0);
  CHECK(set(cable, &buffer, 0, NULL, 4, &frames) == 0);
  // the output: a graph started on the backend, which asks for 64 frames at a time below
  void *graph = NULL;
  int32_t node = 0;
  struct { uint32_t type, subtype, maker, flags, mask; } out_desc = {CC('a', 'u', 'o', 'u'), CC('a', 'h', 'a', 'l'), CC('a', 'p', 'p', 'l'), 0, 0};
  CHECK(FN(int (*)(void **), "_NewAUGraph")(&graph) == 0 && graph);
  CHECK(FN(int (*)(void *, const void *, int32_t *), "_AUGraphAddNode")(graph, &out_desc, &node) == 0);
  g_backend_render = NULL;
  CHECK(FN(int (*)(void *), "_AUGraphStart")(graph) == 0 && g_backend_render);
  static float left[256], right[256];
#define ASK(n) (g_backend_render ? g_backend_render(g_backend_ctx, left, right, (n)) : (void)0)
  void *proc_id = NULL;
  CHECK(FN(int (*)(uint32_t, void *, void *, void **), "_AudioDeviceCreateIOProcID")(cable, (void *)io_proc, &g_io_calls, &proc_id) == 0);
  g_io_calls = 0;
  CHECK(start(cable, proc_id) == 0 && g_handed_started == 1);
  // nothing is handed until two buffers are kept, and the first fades in
  capture_value(0.1f, 1);
  ASK(64);
  CHECK(g_io_calls == 0);  // not handed as captured, and not yet by the output
  capture_value(0.2f, 1);
  ASK(64);
  CHECK(g_io_calls == 1 && g_io_first < 0.01f && fabsf(g_io_last - 0.1f) < 1e-3f && g_handed_calls == 1);
  capture_value(0.3f, 1);
  ASK(64);
  CHECK(g_io_calls == 2 && g_io_first == 0.2f && g_io_last == 0.2f);
  ASK(64);
  CHECK(g_io_calls == 3 && g_io_first == 0.3f && g_io_last == 0.3f);
  // short: the last buffer again, back and forth (of one value here: the same), while the input still comes; once it
  // has stopped (nothing for 25 ms), faded out
  ASK(64);
  CHECK(g_io_calls == 4 && fabsf(g_io_first - 0.3f) < 1e-6f && fabsf(g_io_last - 0.3f) < 1e-6f && g_handed_calls == 3);
  ASK(64);
  CHECK(g_io_calls == 5 && fabsf(g_io_first - 0.3f) < 1e-6f && fabsf(g_io_last - 0.3f) < 1e-6f);
  struct timespec quiet = {0, 30000000};
  nanosleep(&quiet, NULL);
  ASK(64);
  CHECK(g_io_calls == 6 && g_io_first > 0.29f && g_io_last < 0.001f);
  ASK(64);
  CHECK(g_io_calls == 6);  // and a new start, from two kept
  capture_value(0.4f, 2);
  ASK(64);
  CHECK(g_io_calls == 7 && g_io_first < 0.01f && fabsf(g_io_last - 0.4f) < 1e-3f);
  // a larger ask: a buffer for each 64 frames of it
  capture_value(0.5f, 2);
  ASK(128);
  CHECK(g_io_calls == 9 && g_io_last == 0.5f);
  // more than twelve kept: on from the newest two, crossfaded into them
  capture_value(0.6f, 20);
  ASK(64);
  CHECK(g_io_calls == 10 && fabsf(g_io_first - 0.51f) < 2e-3f && fabsf(g_io_last - 0.78f) < 2e-3f);
  ASK(64);
  CHECK(g_io_calls == 11 && fabsf(g_io_first - 0.79f) < 1e-6f);
  // the ring full while no output asks: thrown away, and from what comes once it asks
  capture_value(0.1f, 600);
  ASK(64);
  CHECK(g_io_calls == 11);
  capture_value(0.9f, 2);
  ASK(64);
  CHECK(g_io_calls == 12 && fabsf(g_io_last - 0.9f) < 1e-3f);
  // stopped: nothing more handed, whatever is kept
  CHECK(stop(cable, proc_id) == 0);
  capture_value(0.2f, 2);
  ASK(64);
  CHECK(g_io_calls == 12);
  // RS_AUDIO_INPUT_HAND_OVER=0: handed to the game as captured
  setenv("RS_AUDIO_INPUT_HAND_OVER", "0", 1);
  CHECK(start(cable, proc_id) == 0);
  capture_value(0.7f, 1);
  CHECK(g_io_calls == 13 && g_io_first == 0.7f);
  ASK(64);
  CHECK(g_io_calls == 13);
  CHECK(stop(cable, proc_id) == 0);
  unsetenv("RS_AUDIO_INPUT_HAND_OVER");
  CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceDestroyIOProcID")(cable, proc_id) == 0);
#undef ASK
  CHECK(FN(int (*)(void *), "_AUGraphStop")(graph) == 0);
  CHECK(FN(int (*)(void *), "_DisposeAUGraph")(graph) == 0);
  dw_audio_input_handed = NULL;
  g_only_cable = 0;
  rmdir(home);
  unsetenv("RS_NATIVE_HOME");
  dw_audio_set_backend(NULL);
#undef CC
}

// The cable pulled out while the game plays and put back, beside the PC's own input, which stays (the Linux Mint PC,
// through PulseAudio and in exclusive mode). The game's input manager as it does it (0x10133cbe0, once a second at
// most when told): a scan of the list (0x10133ccb0) that tells devices apart by their UID string's pointer, ends at
// the first device whose layout it can't read, and opens a new one in the first free of ten slots, each with a
// SoundInput of its own, made once; then a pass (0x10133d8b0) that closes each slot whose UID, by its text, is no
// longer listed. A SoundInput opens only when it is closed (0x10133befd), and counts its device's stop and its
// procedure's end as done on noErr or '!dev' alone (0x10133aef0, 0x10133ae10): short of that it stays open in a slot
// that is free, and no device opens there again ("OpenStream failed"); a failed start leaves it open too (InputOn).
static int g_cable_out, g_replug_started, g_replug_stopped, g_replug_fail;
static int g_cable_ended, g_cable_ends_soon;  // the cable's capture ended on its own; each one, as soon as it starts
static dw_audio_capture g_cable_capture;
static void *g_cable_ctx;
static int replug_inputs(dw_audio_input *list, int max) {
  int n = 0;
  if (!__atomic_load_n(&g_cable_out, __ATOMIC_RELAXED) && n < max) {
    memset(&list[n], 0, sizeof list[n]);
    strcpy(list[n].name, "Rocksmith USB Guitar Adapter"), strcpy(list[n].maker, "Hercules");
    strcpy(list[n].uid, "alsa_input.test-cable"), strcpy(list[n].model, "Rocksmith USB Guitar Adapter:12BA:00FF");
    list[n].channels = 1, list[n].usb = 1, list[n++].card = 2;
  }
  if (n < max) {
    memset(&list[n], 0, sizeof list[n]);
    strcpy(list[n].name, "HDA Intel PCH"), strcpy(list[n].uid, "alsa_input.test-builtin");
    list[n].channels = 2, list[n++].card = 1;
  }
  return n;
}
// A capture: the cable's fails while g_replug_fail is set (its card not yet given up by the server, just put back)
static void *replug_capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx) {
  (void)rate, (void)frames;
  if (input->card == 2 && __atomic_load_n(&g_replug_fail, __ATOMIC_RELAXED)) return NULL;
  __atomic_add_fetch(&g_replug_started, 1, __ATOMIC_RELAXED);
  if (input->card == 2) {
    __atomic_store_n(&g_cable_ended, __atomic_load_n(&g_cable_ends_soon, __ATOMIC_RELAXED), __ATOMIC_RELAXED);
    __atomic_store_n(&g_cable_ctx, ctx, __ATOMIC_RELAXED), __atomic_store_n(&g_cable_capture, capture, __ATOMIC_RELEASE);
  }
  return (void *)(intptr_t)(input->card + 1);
}
static int replug_capture_ended(void *handle) { return handle == (void *)3 && __atomic_load_n(&g_cable_ended, __ATOMIC_RELAXED); }
// The cable's level control (its card's, as ALSA's): put at its top by its sound server when the cable comes back
static float g_replug_level = 1.0f;
static int replug_level_get(const dw_audio_input *input, float *level) {
  if (input->card != 2) return 0;
  __atomic_load(&g_replug_level, level, __ATOMIC_RELAXED);
  return 1;
}
static int replug_level_set(const dw_audio_input *input, float level) {
  if (input->card != 2) return 0;
  __atomic_store(&g_replug_level, &level, __ATOMIC_RELAXED);
  return 1;
}
static float replug_level(void) {
  float level;
  __atomic_load(&g_replug_level, &level, __ATOMIC_RELAXED);
  return level;
}
static void replug_capture_stop(void *handle) {
  __atomic_add_fetch(&g_replug_stopped, 1, __ATOMIC_RELAXED);
  if (handle == (void *)3) __atomic_store_n(&g_cable_capture, NULL, __ATOMIC_RELEASE);
}
static int over_heard(uint32_t object, uint32_t count, const void *addresses, void *client) {
  return (void)object, (void)count, (void)addresses, (void)client, 0;
}

typedef struct { uint32_t selector, scope, element; } replug_address;
#define RCC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
static const replug_address k_devices = {RCC('d', 'e', 'v', '#'), RCC('g', 'l', 'o', 'b'), 0};
static const replug_address k_uid = {RCC('u', 'i', 'd', ' '), RCC('g', 'l', 'o', 'b'), 0};
static const replug_address k_over = {RCC('o', 'v', 'e', 'r'), RCC('i', 'n', 'p', 't'), 0};
static struct {
  struct { int state; void *uid; uint32_t id; void *proc_id; } si[10];  // state: 2 closed, 0 open, 1 started (si_state)
  int used[10];                                                         // the slots' flags
  void *failed[16];                                                     // the UIDs that did not open
  int nfailed, open_failed;
} g_game;
#define RGET FN(int (*)(uint32_t, const replug_address *, uint32_t, const void *, uint32_t *, void *), "_AudioObjectGetPropertyData")
static uint32_t replug_list(uint32_t *list) {
  uint32_t size = 0;
  if (FN(int (*)(uint32_t, const replug_address *, uint32_t, const void *, uint32_t *), "_AudioObjectGetPropertyDataSize")(1, &k_devices, 0, NULL, &size)) return 0;
  return RGET(1, &k_devices, 0, NULL, &size, list) ? 0 : size / 4;
}
static int replug_open(int k, uint32_t index) {  // InputOn (0x10133b610): the open (0x10133bee0), then the start
  replug_address buffer = {RCC('f', 's', 'i', 'z'), RCC('i', 'n', 'p', 't'), 0};
  uint32_t list[40], n = replug_list(list), frames = 64;
  if (g_game.si[k].state != 2 || index >= n) return g_game.open_failed++, 0;
  g_game.si[k].id = list[index];
  if (FN(int (*)(uint32_t, const replug_address *, uint32_t, const void *, uint32_t, const void *), "_AudioObjectSetPropertyData")(g_game.si[k].id, &buffer, 0, NULL, 4, &frames) ||
      FN(int (*)(uint32_t, void *, void *, void **), "_AudioDeviceCreateIOProcID")(g_game.si[k].id, (void *)io_proc, &g_io_calls, &g_game.si[k].proc_id) ||
      FN(int (*)(uint32_t, const replug_address *, void *, void *), "_AudioObjectAddPropertyListener")(g_game.si[k].id, &k_over, (void *)over_heard, NULL))
    return g_game.open_failed++, 0;
  g_game.si[k].state = 0;
  if (FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(g_game.si[k].id, g_game.si[k].proc_id)) return 0;  // (left open)
  g_game.si[k].state = 1, g_game.used[k] = 1;
  return 1;
}
static void replug_close(int k) {  // InputOff (0x10133c460): its slot freed first
  const int bad_device = (int)RCC('!', 'd', 'e', 'v'), bad_object = (int)RCC('!', 'o', 'b', 'j');
  g_game.used[k] = 0;
  if (g_game.si[k].state != 1) return;
  int r = FN(int (*)(uint32_t, void *), "_AudioDeviceStop")(g_game.si[k].id, g_game.si[k].proc_id);
  if (r && r != bad_device) return;
  g_game.si[k].state = 0;
  r = FN(int (*)(uint32_t, const replug_address *, void *, void *), "_AudioObjectRemovePropertyListener")(g_game.si[k].id, &k_over, (void *)over_heard, NULL);
  if (r && r != bad_object) return;
  r = FN(int (*)(uint32_t, void *), "_AudioDeviceDestroyIOProcID")(g_game.si[k].id, g_game.si[k].proc_id);
  if (r && r != bad_device) return;
  g_game.si[k].state = 2;
}
static void replug_update(void) {  // told the list has changed: the scan, then the pass
  void (*release)(void *) = FN(void (*)(void *), "_CFRelease");
  uint32_t list[40], n = replug_list(list);
  for (uint32_t i = 0; i < n; i++) {
    void *uid = NULL;
    uint32_t size = sizeof uid;
    if (RGET(list[i], &k_uid, 0, NULL, &size, &uid)) {  // (released all the same: 0x10133d840)
      release(uid);
      continue;
    }
    int known = 0;
    for (int f = 0; f < g_game.nfailed; f++) known |= g_game.failed[f] == uid;
    for (int k = 0; k < 10; k++) known |= g_game.used[k] && g_game.si[k].uid == uid;
    if (known) {
      release(uid);
      continue;
    }
    struct { uint32_t count, pad, channels, bytes; void *data; } layout = {0};
    replug_address in_layout = {RCC('s', 'l', 'a', 'y'), RCC('i', 'n', 'p', 't'), 0};
    size = sizeof layout;
    if (RGET(list[i], &in_layout, 0, NULL, &size, &layout)) {  // (the scan ends here: 0x10133d86e)
      release(uid);
      break;
    }
    int k = 0;
    while (k < 10 && g_game.used[k]) k++;
    if (!layout.channels || k == 10) continue;  // (no slot: on to the next, the UID kept, 0x10133d019)
    if (g_game.si[k].uid != uid) release(g_game.si[k].uid);  // (0x10133cb10)
    g_game.si[k].uid = uid;
    if (!replug_open(k, i) && g_game.nfailed < 16) g_game.failed[g_game.nfailed++] = uid;
  }
  n = replug_list(list);
  for (int k = 0; k < 10; k++) {
    int listed = 0;
    for (uint32_t i = 0; i < n && g_game.used[k] && !listed; i++) {
      void *uid = NULL;
      uint32_t size = sizeof uid;
      if (RGET(list[i], &k_uid, 0, NULL, &size, &uid)) continue;
      listed = FN(long (*)(const void *, const void *, unsigned long), "_CFStringCompare")(g_game.si[k].uid, uid, 1) == 0;
      release(uid);
    }
    if (g_game.used[k] && !listed) replug_close(k);
  }
}
static int replug_open_as(const char *uid_text) {  // the slots running that device
  char text[64];
  int n = 0;
  for (int k = 0; k < 10; k++)
    n += g_game.used[k] && g_game.si[k].state == 1 &&
         FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(g_game.si[k].uid, text, sizeof text, 0x600) &&
         !strcmp(text, uid_text);
  return n;
}
static void replug_told(int cable_out) {  // the cable pulled out or put back: the game told, on the layer's thread
  float top = 1.0f;
  if (!cable_out) __atomic_store(&g_replug_level, &top, __ATOMIC_RELAXED);  // (the server's level for the card)
  __atomic_store_n(&g_cable_out, cable_out, __ATOMIC_RELAXED);
  unsigned change = __atomic_add_fetch(&g_changes, 1, __ATOMIC_RELAXED);
  // (counted from when the layer has seen it: what it tells next is of this change, not the change before told once more)
  for (int i = 0; i < 6000 && __atomic_load_n(&g_changes_read, __ATOMIC_RELAXED) != change; i++) usleep(1000);
  __atomic_store_n(&g_told, 0, __ATOMIC_RELAXED);
  for (int i = 0; i < 60 && !__atomic_load_n(&g_told, __ATOMIC_RELAXED); i++) usleep(100000);
  CHECK(__atomic_load_n(&g_told, __ATOMIC_RELAXED) == 1);
}
static int replug_heard(int handed) {  // the cable's capture running, and (as captured) heard by the game
  dw_audio_capture capture = NULL;
  for (int i = 0; i < 50 && !(capture = __atomic_load_n(&g_cable_capture, __ATOMIC_ACQUIRE)); i++) usleep(100000);
  if (!capture) return 0;
  if (handed) return 1;
  float samples[64];
  for (int i = 0; i < 64; i++) samples[i] = (float)i / 64.0f;
  g_io_calls = 0;
  capture(__atomic_load_n(&g_cable_ctx, __ATOMIC_RELAXED), samples, 64);
  return g_io_calls == 1 && g_io_last == 63.0f / 64.0f;
}

// Inputs of one name, told apart as on the Mac (rs_audio_name_number): the inputs a server makes of one card, all
// by the card's name, and two identical interfaces; never the Real Tone Cables, which the players' code tells apart.
static int g_first_out;  // the first of the interfaces pulled out
static int twin_inputs(dw_audio_input *list, int max) {
  static const struct { const char *name, *uid; int channels, outputs; } k[] = {
      {"Rocksmith USB Guitar Adapter", "twin.cable-2", 1, 0}, {"Rocksmith USB Guitar Adapter", "twin.cable-1", 1, 0},
      {"Twin", "twin.interface-b", 2, 1}, {"Twin", "twin.interface-a", 2, 1},  // (the later one by its uid listed first)
      {"Laptop\xc3\xa9", "twin.mic-1", 1, 0}, {"Laptop\xc3\xa9", "twin.mic-2", 1, 0}};
  int n = 0;
  for (int i = 0; i < 6 && n < max; i++) {
    if (i == 3 && g_first_out) continue;
    memset(&list[n], 0, sizeof list[n]);
    strcpy(list[n].name, k[i].name), strcpy(list[n].uid, k[i].uid);
    list[n].channels = k[i].channels, list[n].usb = 1, list[n].card = 5 + i, list[n].outputs = k[i].outputs;
    n++;
  }
  return n;
}
static void test_audio_names(void) {
  static const dw_audio_backend backend = {.name = "test", .start = backend_start, .stop = backend_stop, .inputs = twin_inputs};
  static const char *const want[][9] = {
      {"Rocksmith USB Guitar Adapter", "Rocksmith USB Guitar Adapter", "Twin 2 channel 1", "Twin 2 channel 2",
       "Twin channel 1", "Twin channel 2", "Laptop\xc3\xa9", "Laptop\xc3\xa9 2", NULL},
      {"Rocksmith USB Guitar Adapter", "Rocksmith USB Guitar Adapter", "Twin channel 1", "Twin channel 2",  // (moved up)
       "Laptop\xc3\xa9", "Laptop\xc3\xa9 2", NULL}};
  const struct { uint32_t selector, scope, element; } devices = {0x64657623 /* 'dev#' */, 0x676c6f62 /* 'glob' */, 0};
  dw_audio_set_backend(&backend);
  for (g_first_out = 0; g_first_out < 2; g_first_out++) {
    uint32_t list[16], size = sizeof list, n = 0;
    CHECK(FN(int (*)(uint32_t, const void *, uint32_t, const void *, uint32_t *, void *), "_AudioObjectGetPropertyData")(1, &devices, 0, NULL, &size, list) == 0);
    for (; want[g_first_out][n]; n++) {
      char text[64] = "";
      CHECK((n + 2) * 4 <= size);  // (the output is the last)
      rs_audio_dev_name(list[n], text, sizeof text);
      CHECK(!strcmp(text, want[g_first_out][n]));
      CHECK(rs_audio_dev_number(list[n]) == 0);  // the name has it: Learn & Play's layer adds none
    }
    CHECK(size == (n + 1) * 4);
  }
  g_first_out = 0;
  dw_audio_set_backend(NULL);
}
static void test_audio_replug(int handed) {
  static const dw_audio_backend direct = {.name = "test", .start = backend_start, .stop = backend_stop, .inputs = replug_inputs,
      .capture_start = replug_capture_start, .capture_stop = replug_capture_stop, .level_get = replug_level_get,
      .level_set = replug_level_set, .changes = backend_changes, .capture_ended = replug_capture_ended};
  static const dw_audio_backend handing = {.name = "test", .start = backend_start, .stop = backend_stop, .inputs = replug_inputs,
      .capture_start = replug_capture_start, .capture_stop = replug_capture_stop, .level_get = replug_level_get,
      .level_set = replug_level_set, .changes = backend_changes, .hand_input = 1, .capture_ended = replug_capture_ended};
  const int bad_device = (int)RCC('!', 'd', 'e', 'v');
  char home[] = "/tmp/rs-layer-test-XXXXXX";
  CHECK(mkdtemp(home) != NULL);
  setenv("RS_NATIVE_HOME", home, 1);
  dw_audio_set_backend(handed ? &handing : &direct);
  dw_audio_input_handed = handed ? input_handed : NULL;
  memset(&g_game, 0, sizeof g_game);
  for (int k = 0; k < 10; k++) g_game.si[k].state = 2;
  __atomic_store_n(&g_replug_started, 0, __ATOMIC_RELAXED), __atomic_store_n(&g_replug_stopped, 0, __ATOMIC_RELAXED);
  __atomic_store_n(&g_handed_started, 0, __ATOMIC_RELAXED), __atomic_store_n(&g_cable_out, 0, __ATOMIC_RELAXED);
  CHECK(FN(int (*)(uint32_t, const replug_address *, void *, void *), "_AudioObjectAddPropertyListener")(1, &k_devices, (void *)devices_changed, &g_told) == 0);
  replug_update();  // at start: both open, once each
  CHECK(replug_open_as("alsa_input.test-cable") == 1 && replug_open_as("alsa_input.test-builtin") == 1 && g_replug_started == 2);
  uint32_t list[40];
  CHECK(replug_list(list) == 3);
  uint32_t cable = list[0];
  // the game's level for it, on the cable's own control; put back there each time its capture starts again
  const replug_address level = {RCC('v', 'o', 'l', 'm'), RCC('i', 'n', 'p', 't'), 0};
  const float given = 0.5f;
  CHECK(FN(int (*)(uint32_t, const replug_address *, uint32_t, const void *, uint32_t, const void *), "_AudioObjectSetPropertyData")(cable, &level, 0, NULL, 4, &given) == 0);
  CHECK(replug_level() == given);
  void *uid = NULL, *again = NULL;
  uint32_t size = sizeof uid;
  CHECK(RGET(list[1], &k_uid, 0, NULL, &size, &uid) == 0 && RGET(list[1], &k_uid, 0, NULL, &size, &again) == 0 && uid == again);  // one string
  // pulled out and put back, the game seeing it gone each time, twice; the cable's capture failing at first the
  // second time (started all the same, and tried again)
  int starts = 2;
  for (int round = 0; round < 2; round++) {
    replug_told(1);  // pulled out: its capture ended, and it is closed, the PC's input left as it is
    CHECK(__atomic_load_n(&g_replug_stopped, __ATOMIC_RELAXED) == round + 1 && !__atomic_load_n(&g_cable_capture, __ATOMIC_RELAXED));
    replug_update();
    CHECK(replug_open_as("alsa_input.test-cable") == 0 && replug_open_as("alsa_input.test-builtin") == 1 && g_game.si[0].state == 2);
    CHECK(FN(int (*)(uint32_t, void *), "_AudioDeviceStart")(cable, NULL) == bad_device);  // CoreAudio's answer: no such device
    void *gone = NULL;
    size = sizeof gone;
    CHECK(RGET(cable, &k_uid, 0, NULL, &size, &gone) != 0 && gone);  // (a string all the same, which the scan releases)
    FN(void (*)(void *), "_CFRelease")(gone);
    __atomic_store_n(&g_replug_fail, round == 1, __ATOMIC_RELAXED);
    replug_told(0);  // put back: opened again, in the slot it had, and heard
    replug_update();
    CHECK(replug_open_as("alsa_input.test-cable") == 1 && replug_open_as("alsa_input.test-builtin") == 1 && g_game.open_failed == 0);
    CHECK(g_game.used[0] && g_game.si[0].id == cable);
    if (round == 1) {
      CHECK(!__atomic_load_n(&g_cable_capture, __ATOMIC_RELAXED));
      __atomic_store_n(&g_replug_fail, 0, __ATOMIC_RELAXED);  // (the watch tries again within 2 s)
    }
    CHECK(replug_heard(handed) && __atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == ++starts);
    CHECK(replug_level() == given);
  }
  // pulled out and put back before the game looked at its list again: the same device to the game, open in the slot
  // it had (not opened a second time, its first unheard), and heard again
  int stopped = __atomic_load_n(&g_replug_stopped, __ATOMIC_RELAXED);
  replug_told(1);
  CHECK(__atomic_load_n(&g_replug_stopped, __ATOMIC_RELAXED) == stopped + 1);
  replug_told(0);
  replug_update();
  CHECK(replug_open_as("alsa_input.test-cable") == 1 && replug_open_as("alsa_input.test-builtin") == 1 && g_game.si[0].state == 1);
  CHECK(replug_heard(handed) && __atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == ++starts);
  CHECK(replug_level() == given);  // (started again by the layer, the game setting nothing)
  if (handed) CHECK(__atomic_load_n(&g_handed_started, __ATOMIC_RELAXED) == starts);  // (each start handed over)
  // the game told once more 1.5 s on (a tell while it looks at its list is lost): its look then opens and closes nothing
  __atomic_store_n(&g_told, 0, __ATOMIC_RELAXED);
  for (int i = 0; i < 30 && !__atomic_load_n(&g_told, __ATOMIC_RELAXED); i++) usleep(100000);
  CHECK(__atomic_load_n(&g_told, __ATOMIC_RELAXED) == 1);
  replug_update();
  CHECK(replug_open_as("alsa_input.test-cable") == 1 && replug_open_as("alsa_input.test-builtin") == 1 && g_game.open_failed == 0);
  CHECK(__atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == starts);
  // its capture ended on its own, its device listed all along (out and back between two of the watch's looks): started
  // again at once, the game told nothing
  usleep(600000);  // (it has run 2 s)
  __atomic_store_n(&g_told, 0, __ATOMIC_RELAXED);
  stopped = __atomic_load_n(&g_replug_stopped, __ATOMIC_RELAXED);
  const float top = 1.0f;
  __atomic_store(&g_replug_level, &top, __ATOMIC_RELAXED);
  __atomic_store_n(&g_cable_ended, 1, __ATOMIC_RELAXED);
  for (int i = 0; i < 20 && __atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == starts; i++) usleep(100000);
  CHECK(__atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == ++starts && __atomic_load_n(&g_replug_stopped, __ATOMIC_RELAXED) == stopped + 1);
  CHECK(replug_heard(handed) && !__atomic_load_n(&g_told, __ATOMIC_RELAXED) && replug_level() == given);
  if (!handed) {
    // one that ends as soon as it has started (refused once connected) is tried again after 2 s, not at each look
    usleep(2500000);  // (it has run 2 s)
    __atomic_store_n(&g_cable_ends_soon, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&g_cable_ended, 1, __ATOMIC_RELAXED);
    for (int i = 0; i < 20 && __atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == starts; i++) usleep(100000);
    CHECK(__atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == ++starts);  // (it had run: started again at once)
    usleep(1600000);
    CHECK(__atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == starts);
    for (int i = 0; i < 20 && __atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == starts; i++) usleep(100000);
    CHECK(__atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == ++starts);
    // pulled out and put back: tried at once
    __atomic_store_n(&g_cable_ends_soon, 0, __ATOMIC_RELAXED);
    replug_told(1);
    replug_told(0);
    CHECK(replug_heard(handed) && __atomic_load_n(&g_replug_started, __ATOMIC_RELAXED) == ++starts);
    replug_update();
    CHECK(replug_open_as("alsa_input.test-cable") == 1 && g_game.si[0].state == 1 && g_game.open_failed == 0);
  }
  // without one string for each, a device's UID is a new string at every read, as CoreAudio's (RS_AUDIO_STABLE_UIDS=0)
  setenv("RS_AUDIO_STABLE_UIDS", "0", 1);
  CHECK(RGET(list[1], &k_uid, 0, NULL, &size, &uid) == 0 && RGET(list[1], &k_uid, 0, NULL, &size, &again) == 0 && uid != again);
  FN(void (*)(void *), "_CFRelease")(uid), FN(void (*)(void *), "_CFRelease")(again);
  unsetenv("RS_AUDIO_STABLE_UIDS");
  for (int k = 0; k < 10; k++) replug_close(k);
  CHECK(g_game.si[0].state == 2 && g_game.si[1].state == 2);
  CHECK(FN(int (*)(uint32_t, const replug_address *, void *, void *), "_AudioObjectRemovePropertyListener")(1, &k_devices, (void *)devices_changed, &g_told) == 0);
  dw_audio_input_handed = NULL;
  __atomic_store_n(&g_handed_started, 0, __ATOMIC_RELAXED);
  rmdir(home);
  unsetenv("RS_NATIVE_HOME");
  dw_audio_set_backend(NULL);
}
#undef RGET
#undef RCC

static void test_audio(void) {
  struct address { uint32_t selector, scope, element; };
#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
  int (*get)(uint32_t, const struct address *, uint32_t, const void *, uint32_t *, void *) =
      FN(int (*)(uint32_t, const struct address *, uint32_t, const void *, uint32_t *, void *), "_AudioObjectGetPropertyData");
  uint32_t device = 0, size = sizeof device, input = 7;
  struct address out_device = {CC('d', 'O', 'u', 't'), CC('g', 'l', 'o', 'b'), 0}, in_device = {CC('d', 'I', 'n', ' '), CC('g', 'l', 'o', 'b'), 0};
  CHECK(get(1, &out_device, 0, NULL, &size, &device) == 0 && device != 0 && size == 4);
  CHECK(get(1, &in_device, 0, NULL, &size, &input) == 0 && input == 0);  // no input device
  struct address name = {CC('l', 'n', 'a', 'm'), CC('g', 'l', 'o', 'b'), 0}, rate = {CC('n', 's', 'r', 't'), CC('g', 'l', 'o', 'b'), 0};
  struct address layout = {CC('s', 'l', 'a', 'y'), CC('o', 'u', 't', 'p'), 0}, unknown = {CC('z', 'z', 'z', 'z'), CC('g', 'l', 'o', 'b'), 0};
  void *string = NULL;
  char text[32];
  size = sizeof string;
  CHECK(get(device, &name, 0, NULL, &size, &string) == 0 && string);
  CHECK(FN(unsigned char (*)(const void *, char *, long, uint32_t), "_CFStringGetCString")(string, text, sizeof text, 0x600) && text[0]);
  FN(void (*)(void *), "_CFRelease")(string);
  double hz = 0;
  size = sizeof hz;
  CHECK(get(device, &rate, 0, NULL, &size, &hz) == 0 && hz == 48000.0);
  struct { uint32_t count, channels, bytes; void *data; } channels = {0, 0, 0, NULL};
  size = sizeof channels;
  CHECK(get(device, &layout, 0, NULL, &size, &channels) == 0 && channels.count == 1);
  size = sizeof text;
  CHECK(get(device, &unknown, 0, NULL, &size, text) == (int)CC('w', 'h', 'o', '?'));
  CHECK(get(0x999, &name, 0, NULL, &size, text) == (int)CC('!', 'o', 'b', 'j'));
  CHECK(FN(unsigned char (*)(uint32_t, const struct address *), "_AudioObjectHasProperty")(device, &rate) == 1);
  CHECK(FN(unsigned char (*)(uint32_t, const struct address *), "_AudioObjectHasProperty")(device, &unknown) == 0);

  // the graph the game makes: a mixer it fills through a callback, into the device's output unit
  void *graph = NULL, *mixer_unit = NULL;
  int32_t out_node = 0, mixer_node = 0;
  struct { uint32_t type, subtype, maker, flags, mask; } out_desc = {CC('a', 'u', 'o', 'u'), CC('a', 'h', 'a', 'l'), CC('a', 'p', 'p', 'l'), 0, 0},
      mixer_desc = {CC('a', 'u', 'm', 'x'), CC('m', 'x', 'm', 'x'), CC('a', 'p', 'p', 'l'), 0, 0}, read_back = {0};
  CHECK(FN(int (*)(void **), "_NewAUGraph")(&graph) == 0 && graph);
  int (*add)(void *, const void *, int32_t *) = FN(int (*)(void *, const void *, int32_t *), "_AUGraphAddNode");
  CHECK(add(graph, &out_desc, &out_node) == 0 && add(graph, &mixer_desc, &mixer_node) == 0 && out_node != mixer_node);
  CHECK(FN(int (*)(void *), "_AUGraphOpen")(graph) == 0);
  CHECK(FN(int (*)(void *, int32_t, void *, void **), "_AUGraphNodeInfo")(graph, mixer_node, &read_back, &mixer_unit) == 0 && mixer_unit && read_back.subtype == mixer_desc.subtype);
  struct { double rate; uint32_t format, flags, bpp, fpp, bpf, channels, bits, reserved; } format = {48000.0, CC('l', 'p', 'c', 'm'), 0x29, 4, 1, 4, 2, 32, 0};
  CHECK(FN(int (*)(void *, uint32_t, uint32_t, uint32_t, const void *, uint32_t), "_AudioUnitSetProperty")(mixer_unit, 8, 1, 0, &format, sizeof format) == 0);
  struct { void *proc, *ref; } callback = {(void *)render, &g_render_calls};
  CHECK(FN(int (*)(void *, int32_t, uint32_t, const void *), "_AUGraphSetNodeInputCallback")(graph, mixer_node, 0, &callback) == 0);
  CHECK(FN(int (*)(void *, int32_t, uint32_t, int32_t, uint32_t), "_AUGraphConnectNodeInput")(graph, mixer_node, 0, out_node, 0) == 0);
  CHECK(FN(int (*)(void *), "_AUGraphInitialize")(graph) == 0 && FN(int (*)(void *), "_AUGraphStart")(graph) == 0);
  struct timespec wait = {0, 60000000};  // 60 ms: eleven buffers of 256 frames at 48,000 Hz
  nanosleep(&wait, NULL);
  CHECK(FN(int (*)(void *), "_AUGraphStop")(graph) == 0);
  int calls = g_render_calls;
  CHECK(calls >= 5 && calls <= 20 && g_render_shape_ok);
  nanosleep(&wait, NULL);
  CHECK(g_render_calls == calls);  // stopped
  CHECK(FN(int (*)(void *), "_DisposeAUGraph")(graph) == 0);

  // with a backend: no clock thread; the backend asks for the sound and gets what the game's callback filled
  static const dw_audio_backend backend = {.name = "test", .start = backend_start, .stop = backend_stop};
  dw_audio_set_backend(&backend);
  CHECK(FN(int (*)(void **), "_NewAUGraph")(&graph) == 0);
  CHECK(add(graph, &out_desc, &out_node) == 0 && add(graph, &mixer_desc, &mixer_node) == 0);
  CHECK(FN(int (*)(void *, int32_t, void *, void **), "_AUGraphNodeInfo")(graph, mixer_node, NULL, &mixer_unit) == 0);
  CHECK(FN(int (*)(void *, uint32_t, uint32_t, uint32_t, const void *, uint32_t), "_AudioUnitSetProperty")(mixer_unit, 8, 1, 0, &format, sizeof format) == 0);
  struct { void *proc, *ref; } tone = {(void *)render_tone, NULL};
  CHECK(FN(int (*)(void *, int32_t, uint32_t, const void *), "_AUGraphSetNodeInputCallback")(graph, mixer_node, 0, &tone) == 0);
  CHECK(FN(int (*)(void *), "_AUGraphStart")(graph) == 0 && g_backend_started == 1 && g_backend_render);
  float left[256], right[256];
  memset(left, 0x7f, sizeof left);
  memset(right, 0x7f, sizeof right);
  if (g_backend_render) g_backend_render(g_backend_ctx, left, right, 256);
  CHECK(left[0] == 0.25f && left[255] == 0.25f && right[0] == -0.5f && right[255] == -0.5f);
  CHECK(FN(int (*)(void *), "_AUGraphStop")(graph) == 0 && g_backend_stopped == 1);
  CHECK(FN(int (*)(void *), "_DisposeAUGraph")(graph) == 0);
  dw_audio_set_backend(NULL);
#undef CC
}

int main(void) {
  setenv("RS_DARWIN_LOG", "0", 1);  // what the layer refuses below is refused on purpose
  dw_init();
  test_static_initializers();
  test_timed_waits();
  test_static_initializer_race();
  test_threads();
  test_mach();
  test_sysctl();
  test_allocation();
  test_libc();
  test_net();
  test_files();
  test_cf();
  test_display();
  test_audio();
  test_audio_input();
  test_audio_handed();
  test_audio_names();
  test_audio_replug(0);
  test_audio_replug(1);
  test_tables();
  test_errno();
  test_pthread();
  test_objects();
  test_rune();
  if (g_failed) {
    printf("the Darwin layer: %d checks failed\n", g_failed);
    return 1;
  }
  size_t nf, nd;
  dw_functions(&nf);
  dw_objects(&nd);
  printf("the Darwin layer: %zu functions and %zu objects, all checks passed\n", nf, nd);
  return 0;
}
