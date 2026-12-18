// The real-time threads' run-time limit (src/audio_common.c): a thread made real-time as the game's audio threads are
// runs 400 ms without a pause, twice the limit, and the program goes on. The warning before the limit makes it
// ordinary at once; after the rest it is real-time again, and the warning is back before the limit, so a second run of
// 400 ms ends the same way. Without the warning the kernel ends the program at 200 ms with SIGKILL.
//
// Where no thread can be made real-time (no RTKit for a program started over SSH, a container) it says so and passes:
// run it from the desktop's session, or through the user's service manager (systemd-run --user --wait).
//
//   rt_test
#define _GNU_SOURCE
#include <sched.h>
#include <stdio.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include "rsl_audio.h"

static int failures;
#define CHECK(c, ...)                         \
  do {                                        \
    if (!(c)) {                               \
      fprintf(stderr, "FAIL: " __VA_ARGS__); \
      fprintf(stderr, "\n");                  \
      failures++;                             \
    }                                         \
  } while (0)

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

// MS milliseconds on the processor, with no call that waits
static void run_on(int ms) {
  volatile unsigned long n = 0;
  for (double end = now() + ms / 1000.0; now() < end;) n++;
  (void)n;
}

static int policy(void) { return sched_getscheduler(0) & ~SCHED_RESET_ON_FORK; }

static void limit_has_warning(const char *when) {
  struct rlimit l;
  CHECK(!getrlimit(RLIMIT_RTTIME, &l), "no run-time limit to read");
  if (l.rlim_max != RLIM_INFINITY)
    CHECK(l.rlim_cur == l.rlim_max / 4 * 3, "%s: the warning is at %lld us of a limit of %lld, not three quarters", when,
          (long long)l.rlim_cur, (long long)l.rlim_max);
}

int main(void) {
  if (rsl_audio_realtime()) {
    printf("rt_test: no real-time thread here (the scheduler, the portal and RTKit said no): skipped\n");
    return 0;
  }
  CHECK(policy() == SCHED_RR, "the thread made real-time has policy %d", policy());
  limit_has_warning("made real-time");
  for (int round = 1; round <= 2; round++) {
    run_on(400);  // (past the limit: SIGKILL, and no line below, where the warning does nothing)
    CHECK(policy() == SCHED_OTHER, "round %d: after 400 ms without a pause the thread is still real-time", round);
    sleep(7);  // the rest, 5 s, and RTKit's answer
    CHECK(policy() == SCHED_RR, "round %d: the thread is not real-time again after the rest", round);
    limit_has_warning("after the rest");
  }
  if (failures) return 1;
  printf("rt_test: a real-time thread ran 400 ms without a pause twice, was ordinary for the rest and real-time again\n");
  return 0;
}
