// A count that one thread moves and another sleeps on: how the output's callback asks a game's sound engine for the
// next piece and waits for it (RS_AUDIO_ONE_CALLBACK: overrides/src/audio_ask.c, win-x86/shims/audio/wa_ask.c,
// win32_lastmoment.c). Both are real-time threads, so nothing here takes a lock or makes memory. One thread waits on a
// bell at a time; a wait may end early, and its caller looks again.
//
// On Linux the sleep is a futex on the count. On macOS and iOS it is a Mach semaphore: macOS has had a wait on an
// address for programs since 14.4 alone. A signal more than there are waits only ends the next one early.
#ifndef RS_AUDIO_BELL_H
#define RS_AUDIO_BELL_H

#include <stdatomic.h>
#include <stdint.h>
#include <time.h>

#ifdef __linux__
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#else
#include <mach/mach_init.h>
#include <mach/mach_time.h>
#include <mach/semaphore.h>
#include <mach/task.h>
#endif

typedef struct {
  _Atomic uint32_t count;  // zeroed at first; whoever waits compares it with what it was
  _Atomic int waiting;
#ifndef __linux__
  semaphore_t semaphore;   // made by the first wait, and kept
#endif
} rs_audio_bell;

static inline int64_t rs_audio_now_ns(void) {
#ifdef __linux__
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
#else
  return (int64_t)clock_gettime_nsec_np(CLOCK_UPTIME_RAW);  // (CLOCK_MONOTONIC there goes by microseconds)
#endif
}

static inline uint32_t rs_audio_bell_count(rs_audio_bell *b) { return atomic_load(&b->count); }

// The one who waits woken, if anyone does; what it waits for has been stored before
static inline void rs_audio_bell_wake(rs_audio_bell *b) {
  if (!atomic_load(&b->waiting)) return;
#ifdef __linux__
  syscall(SYS_futex, (uint32_t *)&b->count, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
#else
  semaphore_signal(b->semaphore);
#endif
}

static inline void rs_audio_bell_ring(rs_audio_bell *b) {
  atomic_fetch_add(&b->count, 1);
  rs_audio_bell_wake(b);
}

// Until the count is no longer WAS, for NS nanoseconds at most
static inline void rs_audio_bell_wait(rs_audio_bell *b, uint32_t was, int64_t ns) {
  if (ns <= 0) return;
#ifndef __linux__
  if (!b->semaphore && semaphore_create(mach_task_self(), &b->semaphore, SYNC_POLICY_FIFO, 0) != KERN_SUCCESS) {
    const struct timespec nap = {0, 50000};
    b->semaphore = 0;
    nanosleep(&nap, NULL);
    return;
  }
#endif
  atomic_store(&b->waiting, 1);
  if (atomic_load(&b->count) == was) {
#ifdef __linux__
    struct timespec t = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
    syscall(SYS_futex, (uint32_t *)&b->count, FUTEX_WAIT_PRIVATE, was, &t, NULL, 0);
#else
    mach_timespec_t t = {(unsigned)(ns / 1000000000), (clock_res_t)(ns % 1000000000)};
    semaphore_timedwait(b->semaphore, t);
#endif
  }
  atomic_store(&b->waiting, 0);
}

#endif
