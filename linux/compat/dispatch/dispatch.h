// Grand Central Dispatch's semaphores, the part of it the project's shared code uses on Linux (Learn & Play's waveIn,
// win-x86/shims/audio/wa_winmm.c: a worker woken by the input or after 50 ms): a semaphore is a POSIX one of its
// own, and a time is CLOCK_MONOTONIC's nanoseconds, waited for with sem_clockwait (glibc 2.30 and up).
#ifndef RS_COMPAT_DISPATCH_H
#define RS_COMPAT_DISPATCH_H

#include <errno.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

typedef sem_t *dispatch_semaphore_t;
typedef uint64_t dispatch_time_t;

#define DISPATCH_TIME_NOW ((dispatch_time_t)0)
#define DISPATCH_TIME_FOREVER (~(dispatch_time_t)0)
#ifndef NSEC_PER_SEC
#define NSEC_PER_SEC 1000000000ull
#define NSEC_PER_MSEC 1000000ull
#define NSEC_PER_USEC 1000ull
#endif

static inline dispatch_semaphore_t dispatch_semaphore_create(long value) {
  sem_t *s = malloc(sizeof *s);
  if (s && sem_init(s, 0, (unsigned)value) != 0) {
    free(s);
    s = NULL;
  }
  return s;
}

static inline void dispatch_release(dispatch_semaphore_t s) {
  if (!s) return;
  sem_destroy(s);
  free(s);
}

// 1 when a waiter was woken, as Darwin's says; here it is 0 (it is not known), which no caller here reads
static inline long dispatch_semaphore_signal(dispatch_semaphore_t s) {
  sem_post(s);
  return 0;
}

// WHEN on CLOCK_MONOTONIC, DELTA nanoseconds after it (DISPATCH_TIME_NOW: now)
static inline dispatch_time_t dispatch_time(dispatch_time_t when, int64_t delta) {
  if (when == DISPATCH_TIME_FOREVER) return when;
  if (when == DISPATCH_TIME_NOW) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    when = (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
  }
  return delta < 0 && (uint64_t)-delta > when ? 1 : when + (uint64_t)delta;
}

// 0 once the semaphore is had, nonzero when WHEN came first
static inline long dispatch_semaphore_wait(dispatch_semaphore_t s, dispatch_time_t when) {
  if (when == DISPATCH_TIME_FOREVER) {
    while (sem_wait(s) != 0)
      if (errno != EINTR) return -1;
    return 0;
  }
  struct timespec t = {(time_t)(when / 1000000000ull), (long)(when % 1000000000ull)};
  while (sem_clockwait(s, CLOCK_MONOTONIC, &t) != 0)
    if (errno != EINTR) return -1;
  return 0;
}

#endif
